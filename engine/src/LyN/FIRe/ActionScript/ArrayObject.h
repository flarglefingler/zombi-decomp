#pragma once

#include "FIRe/ActionScript/ActionScriptObject.h"

// An Array: its elements are properties named by their indices and `length` (DontEnum |
// DontDelete) a property too; setting an index past the end raises `length`, setting `length`
// drops the elements past it (Flash 8's, after Ruffle's set_local, MIT). The Array methods are
// generic over any object's `length` and indices (builtins/array.cpp).
namespace LyN::FIRe::ActionScript {

class ArrayObject : public Object {
public:
    explicit ArrayObject(Value proto);
    Class cls() const override { return Class::Array; }

protected:
    bool setLocal(Runtime& rt, const std::string& name, const Value& value) override;
};

// An array-like object's `length` (ToInt32), elements and their names
i32 arrayLength(Runtime& rt, Object* o);
void setArrayLength(Runtime& rt, Object* o, i32 length);
Value arrayElement(Runtime& rt, Object* o, i32 index);
void setArrayElement(Runtime& rt, Object* o, i32 index, const Value& value);
void deleteArrayElement(Runtime& rt, Object* o, i32 index);

// "0", "1", ... as an index (no sign, no leading zeros), -1 if not one
i32 arrayIndex(const std::string& name);

}  // namespace LyN::FIRe::ActionScript
