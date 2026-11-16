#pragma once

#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "FIRe/ActionScript/Gc.h"
#include "FIRe/ActionScript/Value.h"

// ActionScript objects (AVM1, docs/formats/fire.md 8.5): properties in creation order, each with
// ASSetPropFlags' attributes, or virtual (Object.addProperty's getter and setter); the prototype
// chain through the `__proto__` property; `__resolve` for what isn't found. The member operations
// (get, set, has, delete, enumerate) follow Flash 8's rules (case-sensitive names: all nine movies
// are SWF 8), with Ruffle (MIT) read for the edge cases. Subclasses: functions (function.h),
// arrays, boxed primitives, `super` (builtins) and the display objects' (stage_object.h).
namespace LyN::FIRe::ActionScript {

class Runtime;
class Function;

// ASSetPropFlags' bits
enum Attribute : u8 { kDontEnum = 1, kDontDelete = 2, kReadOnly = 4 };

struct Property {
    Value value;
    Function* getter = nullptr;  // a virtual property (addProperty)
    Function* setter = nullptr;
    bool isVirtual = false;
    u8 attributes = 0;

    bool enumerable() const { return !(attributes & kDontEnum); }
};

// Properties in creation order, found by name
class PropertyMap {
public:
    Property* find(const std::string& name);
    const Property* find(const std::string& name) const;

    // The property, made at the end if absent
    Property& insert(const std::string& name);
    bool erase(const std::string& name);
    const std::vector<std::pair<std::string, Property>>& entries() const { return entries_; }
    std::vector<std::pair<std::string, Property>>& entries() { return entries_; }

private:
    std::vector<std::pair<std::string, Property>> entries_;
    std::unordered_map<std::string, u32> index_;
};

class Object : public GcCell {
public:
    enum class Class : u8 { Object, Function, Array, String, Number, Boolean, Stage, Super, TextFormat };

    // proto: the `__proto__` (undefined for none)
    explicit Object(Value proto = Value());
    ~Object() override = default;

    virtual Class cls() const { return Class::Object; }
    Function* asFunction();
    bool isFunction() const { return cls() == Class::Function; }

    PropertyMap& properties() { return props_; }
    const PropertyMap& properties() const { return props_; }

    // An own data property set as it is, attributes and all (the natives' set-up; DefineLocal)
    void define(const std::string& name, Value value, u8 attributes = 0);

    // An own virtual property (addProperty)
    void defineVirtual(const std::string& name, Function* getter, Function* setter, u8 attributes = 0);
    Value proto() const;  // `__proto__`
    bool hasOwn(const std::string& name) const { return props_.find(name) != nullptr; }

    // Member operations, Flash 8's
    Value get(Runtime& rt, const std::string& name);

    // Found (an own property, a stage object's child or display property, or on the prototype
    // chain, a getter run, then __resolve): true with the value and the prototype depth it was
    // found at (for `super`)
    bool find(Runtime& rt, const std::string& name, const Value& thisVal, Value& out, u8& depth, bool resolve);
    void set(Runtime& rt, const std::string& name, const Value& value);
    bool has(Runtime& rt, const std::string& name);  // here or on the prototype chain
    bool remove(Runtime& rt, const std::string& name);  // `delete`: false if DontDelete or absent

    // The names for-in visits, in its order: the prototypes' first, then the own ones from the
    // most recent, then a clip's named children from the highest depth
    std::vector<std::string> keys(Runtime& rt, bool includeHidden = false);

    // A method by name, called with this object (undefined if there's none)
    Value callMethod(Runtime& rt, const std::string& name, std::span<const Value> args);

    // A prototype's interfaces (ImplementsOp's: the interfaces' prototypes), which instanceof
    // follows
    std::vector<Object*>& interfaces() { return interfaces_; }

    void trace(Tracer& t) override;

protected:
    // A subclass's own members beyond its properties (a clip's children and _x...): after the own
    // properties for a get, before the write for a set (true: handled)
    virtual bool getLocal(Runtime& rt, const std::string& name, Value& out) { return false; }
    virtual bool setLocal(Runtime& rt, const std::string& name, const Value& value) { return false; }
    virtual bool hasLocal(Runtime& rt, const std::string& name) { return false; }
    virtual void localKeys(std::vector<std::string>& keys) {}

private:
    friend class StageObject;
    PropertyMap props_;
    std::vector<Object*> interfaces_;
};

// A primitive boxed by new String / Number / Boolean or for a method call
class PrimitiveObject : public Object {
public:
    PrimitiveObject(Class cls, Value value, Value proto)
        : Object(std::move(proto)), cls_(cls), value_(std::move(value)) {}
    Class cls() const override { return cls_; }
    const Value& value() const { return value_; }
    void setValue(Value v) { value_ = std::move(v); }

private:
    Class cls_;
    Value value_;
};

}  // namespace LyN::FIRe::ActionScript
