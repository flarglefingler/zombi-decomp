#pragma once

#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptObject.h"

// `super` in a method (AS2's, compiled to a register or a local named "super"): `this` seen one
// prototype level above the method's (Ruffle's SuperObject, MIT, read for it). `super(args)` runs
// that level's __constructor__ on `this`; `super.m(args)` finds `m` from that level up and runs it
// with `this`; `super.name` reads from that level up (so `super.__proto__` is the level's own).
namespace LyN::FIRe::ActionScript {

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

    void trace(Tracer& t) override;

protected:
    bool getLocal(Runtime& rt, const std::string& name, Value& out) override;
    bool hasLocal(Runtime& rt, const std::string& name) override;

private:
    Object* baseProto() const;

    Object* this_;
    u8 depth_;
};

}  // namespace LyN::FIRe::ActionScript
