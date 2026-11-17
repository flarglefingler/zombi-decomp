#pragma once

#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <functional>
#include <map>
#include <memory>

#include "FIRe/ActionScript/Gc.h"
#include "FIRe/ActionScript/Value.h"

// The ActionScript object model (AVM1), in the order each type needs the one before it:
//   Property, PropertyMap   an object's properties in creation order, found by name,
//   Object                  the base of everything: properties, the `__proto__` chain, get / set / delete / for-in,
//   PrimitiveObject         a string, number or boolean boxed as an object,
//   ArrayObject             an Array (its `length` and indexed elements),
//   SuperObject             `super` inside a method (one prototype level up),
//   Function, NativeFunction, FunctionCode, ScriptFunction
//                           the functions: the engine's own natives and the movies' DefineFunction / DefineFunction2,
//   Scope                   the scope chain that variables resolve through.
// Was: ActionScriptObject.h (Property, PropertyMap, Object, PrimitiveObject), ArrayObject.h, SuperObject.h,
// Function.h (Function, NativeFunction, FunctionCode, ScriptFunction), Scope.h.
// Specified by docs/formats/fire.md 8.5 to 8.10 (objects, arrays, functions, scopes) as the comments below cite.

namespace LyN::FIRe::ActionScript {

class Runtime;
class Function;
class Scope;
class StageObject;
class Object;

// ActionScript objects (AVM1, docs/formats/fire.md 8.5): properties in creation order, each with
// ASSetPropFlags' attributes, or virtual (Object.addProperty's getter and setter); the prototype
// chain through the `__proto__` property; `__resolve` for what isn't found. The member operations
// (get, set, has, delete, enumerate) follow Flash 8's rules (case-sensitive names: all nine movies
// are SWF 8), with Ruffle (MIT) read for the edge cases. Subclasses: functions (function.h),
// arrays, boxed primitives, `super` (builtins) and the display objects' (stage_object.h).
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

    void trace(Tracer& tracer) override;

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
    void setValue(Value newValue) { value_ = std::move(newValue); }

private:
    Class cls_;
    Value value_;
};

// An Array: its elements are properties named by their indices and `length` (DontEnum |
// DontDelete) a property too; setting an index past the end raises `length`, setting `length`
// drops the elements past it (Flash 8's, after Ruffle's set_local, MIT). The Array methods are
// generic over any object's `length` and indices (builtins/array.cpp).
class ArrayObject : public Object {
public:
    explicit ArrayObject(Value proto);
    Class cls() const override { return Class::Array; }

protected:
    bool setLocal(Runtime& rt, const std::string& name, const Value& value) override;
};

// An array-like object's `length` (ToInt32), elements and their names
i32 arrayLength(Runtime& rt, Object* object);
void setArrayLength(Runtime& rt, Object* object, i32 length);
Value arrayElement(Runtime& rt, Object* object, i32 index);
void setArrayElement(Runtime& rt, Object* object, i32 index, const Value& value);
void deleteArrayElement(Runtime& rt, Object* object, i32 index);

// "0", "1", ... as an index (no sign, no leading zeros), -1 if not one
i32 arrayIndex(const std::string& name);

// A call's arguments, and one of them (undefined past the end)
using Args = std::span<const Value>;
inline const Value& arg(Args args, size_t index) {
    static const Value kUndefined;
    return index < args.size() ? args[index] : kUndefined;
}

// `super` in a method (AS2's, compiled to a register or a local named "super"): `this` seen one
// prototype level above the method's (Ruffle's SuperObject, MIT, read for it). `super(args)` runs
// that level's __constructor__ on `this`; `super.m(args)` finds `m` from that level up and runs it
// with `this`; `super.name` reads from that level up (so `super.__proto__` is the level's own).
class SuperObject : public Object {
public:
    // `depth`: the prototype depth the running method was found at
    SuperObject(Runtime& rt, Object* thisObj, u8 depth);
    Class cls() const override { return Class::Super; }

    Object* thisObject() const { return this_; }

    // super(args)
    Value construct(Runtime& rt, Args args);

    // super.name(args)
    Value callMethod(Runtime& rt, const std::string& name, Args args);

    void trace(Tracer& tracer) override;

protected:
    bool getLocal(Runtime& rt, const std::string& name, Value& out) override;
    bool hasLocal(Runtime& rt, const std::string& name) override;

private:
    Object* baseProto() const;

    Object* this_;
    u8 depth_;
};

// ActionScript functions (docs/formats/fire.md 8.5): native ones (the built-ins, FIRe's own) and
// the movies' (DefineFunction, DefineFunction2: their parameters, registers and preload flags,
// the scope and constant pool they close over, the clip they were defined on). A function is an
// object; `new F` makes an object whose __proto__ is F.prototype and runs F on it.
class Function : public Object {
public:
    explicit Function(Value proto) : Object(std::move(proto)) {}
    Class cls() const override { return Class::Function; }

    // Called with `this` (any value) and the prototype depth the method was found at (`super`)
    virtual Value call(Runtime& rt, const Value& thisVal, Args args, u8 depth = 0) = 0;

    // `new`: an object whose __proto__ is `prototype`, with __constructor__ (DontEnum), the
    // function run on it (a native constructor's result is the result)
    Value construct(Runtime& rt, Args args);

    // The constructor run on an existing object (a registered class on a clip)
    void constructOn(Runtime& rt, Object* object, Args args, u8 depth = 1);

    // As a constructor (`super()`): the native constructor if there's one, else the function
    virtual Value callConstructor(Runtime& rt, const Value& thisVal, Args args, u8 depth) {
        return call(rt, thisVal, args, depth);
    }

protected:
    virtual bool nativeConstructor() const { return false; }
};

using NativeFn = std::function<Value(Runtime& rt, const Value& thisVal, Args args)>;

class NativeFunction : public Function {
public:
    // constructorCallback: what `new` runs (its result is the result); without one, `callback`
    NativeFunction(Value proto, NativeFn callback, NativeFn constructorCallback = nullptr)
        : Function(std::move(proto)), callback_(std::move(callback)),
          constructorCallback_(std::move(constructorCallback)) {}
    Value call(Runtime& rt, const Value& thisVal, Args args, u8 depth = 0) override;
    Value callConstructor(Runtime& rt, const Value& thisVal, Args args, u8 depth) override;
    u64 calls() const { return calls_; }  // how often it ran (as/coverage.h)

    // Per call shape (`this` and the arguments' types, as/coverage.h), kept only while the coverage is on
    const std::map<std::string, u64>& signatures() const { return signatures_; }

protected:
    bool nativeConstructor() const override { return constructorCallback_ != nullptr; }

private:
    NativeFn callback_;
    NativeFn constructorCallback_;
    u64 calls_ = 0;
    std::map<std::string, u64> signatures_;
};

using ConstantPool = std::vector<std::string>;

// DefineFunction / DefineFunction2's record
struct FunctionCode {
    std::string name;
    bool v2 = false;  // DefineFunction2
    u8 registerCount = 0;
    u16 flags = 0;  // DefineFunction2's: preload / suppress this, arguments, super; preload _root, _parent, _global
    struct Param {
        u8 reg = 0;  // 0: a named local
        std::string name;
    };

    std::vector<Param> params;
    std::span<const u8> code;

    enum Flag : u16 {
        kPreloadThis = 0x01,
        kSuppressThis = 0x02,
        kPreloadArguments = 0x04,
        kSuppressArguments = 0x08,
        kPreloadSuper = 0x10,
        kSuppressSuper = 0x20,
        kPreloadRoot = 0x40,
        kPreloadParent = 0x80,
        kPreloadGlobal = 0x100,
    };
};

class ScriptFunction : public Function {
public:
    ScriptFunction(Value proto, std::shared_ptr<const FunctionCode> code, Scope* scope,
                   std::shared_ptr<const ConstantPool> pool, StageObject* baseClip, u8 swfVersion)
        : Function(std::move(proto)), code_(std::move(code)), scope_(scope), pool_(std::move(pool)),
          baseClip_(baseClip), swfVersion_(swfVersion) {}

    Value call(Runtime& rt, const Value& thisVal, Args args, u8 depth = 0) override;
    void trace(Tracer& tracer) override;

    const FunctionCode& code() const { return *code_; }
    Scope* scope() const { return scope_; }
    const std::shared_ptr<const ConstantPool>& pool() const { return pool_; }
    StageObject* baseClip() const { return baseClip_; }
    u8 swfVersion() const { return swfVersion_; }

private:
    std::shared_ptr<const FunctionCode> code_;
    Scope* scope_;
    std::shared_ptr<const ConstantPool> pool_;
    StageObject* baseClip_;
    u8 swfVersion_;
};

// The scope chain variables resolve through (docs/formats/fire.md 8.5): a function's locals, the
// scopes it closed over (SWF 6+), the target clip, and _global at the bottom. Ruffle's (MIT)
// Scope was read for the rules of `set` and `defineLocal`.
class Scope : public GcCell {
public:
    enum class Kind : u8 { Global, Target, Local, With };

    Scope(Scope* parent, Kind kind, Object* object) : parent_(parent), kind_(kind), object_(object) {}

    Scope* parent() const { return parent_; }
    Kind kind() const { return kind_; }
    Object* object() const { return object_; }

    // A copy of the chain with its target scope's object replaced (SetTarget, a clip's code)
    static Scope* withTarget(Runtime& rt, Scope* scope, Object* clip);

    // The first scope object that has the variable (on itself or its prototypes): its value and
    // the object; undefined and null if none. A scope on a removed clip stands for `removed`.
    Value resolve(Runtime& rt, const std::string& name, Object** holder, Object* removed);

    // SetVariable: the first scope with the variable, or the target clip; else _global
    void set(Runtime& rt, const std::string& name, const Value& value, Object* removed);

    // DefineLocal: this scope's object (a `with` scope's own property, else its parent's)
    void defineLocal(Runtime& rt, const std::string& name, const Value& value);

    // Delete2's: from the first scope that has it
    bool remove(Runtime& rt, const std::string& name);

    void trace(Tracer& tracer) override;

private:
    Scope* parent_;
    Kind kind_;
    Object* object_;
};

}  // namespace LyN::FIRe::ActionScript
