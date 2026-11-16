#pragma once

#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "FIRe/ActionScript/ActionScriptObject.h"

// ActionScript functions (docs/formats/fire.md 8.5): native ones (the built-ins, FIRe's own) and
// the movies' (DefineFunction, DefineFunction2: their parameters, registers and preload flags,
// the scope and constant pool they close over, the clip they were defined on). A function is an
// object; `new F` makes an object whose __proto__ is F.prototype and runs F on it.
namespace LyN::FIRe::ActionScript {

class Scope;
class StageObject;

using Args = std::span<const Value>;
inline const Value& arg(Args args, size_t i) {
    static const Value kUndefined;
    return i < args.size() ? args[i] : kUndefined;
}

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
    // ctor: what `new` runs (its result is the result); without one, `fn`
    NativeFunction(Value proto, NativeFn fn, NativeFn ctor = nullptr)
        : Function(std::move(proto)), fn_(std::move(fn)), ctor_(std::move(ctor)) {}
    Value call(Runtime& rt, const Value& thisVal, Args args, u8 depth = 0) override;
    Value callConstructor(Runtime& rt, const Value& thisVal, Args args, u8 depth) override;
    u64 calls() const { return calls_; }  // how often it ran (as/coverage.h)

    // Per call shape (`this` and the arguments' types, as/coverage.h), kept only while the coverage is on
    const std::map<std::string, u64>& signatures() const { return signatures_; }

protected:
    bool nativeConstructor() const override { return ctor_ != nullptr; }

private:
    NativeFn fn_, ctor_;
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
    void trace(Tracer& t) override;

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

}  // namespace LyN::FIRe::ActionScript
