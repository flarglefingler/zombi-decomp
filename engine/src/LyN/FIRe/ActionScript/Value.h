#pragma once

#include <string>
#include <utility>

#include "Gear/Core/Types.h"

// An ActionScript value (the SWF specification's AVM1, SWF 5-8; docs/formats/fire.md 8.5):
// undefined, null, a boolean, a number (an IEEE double), a string or an object. Strings are kept
// in UTF-8 here; ActionScript's are UTF-16, which the String methods index (strings.h). Movie
// clips and text fields are objects (StageObject) that lose their display object when it goes.
namespace LyN::FIRe::ActionScript {

class Object;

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

}  // namespace LyN::FIRe::ActionScript
