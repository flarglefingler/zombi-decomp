#pragma once

#include <string>

#include "FIRe/ActionScript/Gc.h"
#include "FIRe/ActionScript/Value.h"

// The scope chain variables resolve through (docs/formats/fire.md 8.5): a function's locals, the
// scopes it closed over (SWF 6+), the target clip, and _global at the bottom. Ruffle's (MIT)
// Scope was read for the rules of `set` and `defineLocal`.
namespace LyN::FIRe::ActionScript {

class Object;
class Runtime;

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

    void trace(Tracer& t) override;

private:
    Scope* parent_;
    Kind kind_;
    Object* object_;
};

}  // namespace LyN::FIRe::ActionScript
