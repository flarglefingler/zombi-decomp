#pragma once

#include <memory>
#include <span>
#include <string>
#include <vector>

#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/Value.h"

namespace LyN::FIRe {
class DisplayObject;
class MovieClip;
}  // namespace LyN::FIRe

// One running piece of ActionScript: a frame script, an init action, an event's code or a call
// of a script function, and the action dispatcher that runs its bytecode (the SWF specification's
// actions, SWF 5-8; docs/formats/fire.md 8.5). It holds the stack, the registers, the constant
// pool, the scope chain, `this`, the clip the code belongs to (its base) and the SetTarget one.
// FIRe's dispatcher is 0xB201F0; where its actions differ from Flash 8's and that's traced, the
// code follows the exe (Trace is a Pop, GetTime the wall clock since the movie loaded).
namespace LyN::FIRe::ActionScript {

class Runtime;
class Scope;
class StageObject;

class Activation {
public:
    // Code on a clip's timeline (DoAction, DoInitAction, a clip event): the clip as `this`, base
    // and target, scoped over _global
    static void runClipCode(Runtime& runtime, StageObject* clip, std::span<const u8> code, const char* what);

    // A script function called with `this`, its arguments and the prototype depth for `super`
    static Value runFunction(Runtime& runtime, ScriptFunction& scriptFunction, const Value& thisVal, Args args,
                             u8 depth);

private:
    Activation(Runtime& runtime, Scope* scope, Value thisVal, StageObject* baseClip, u8 swfVersion,
               std::shared_ptr<const ConstantPool> pool, Value* registers, u32 registerCount);

    // Runs the code to its end, an End or a Return: the returned value
    Value run(std::span<const u8> code);

    // The stack (popping an empty one gives undefined)
    void push(Value value) { stack_.push_back(std::move(value)); }
    Value pop();
    std::vector<Value> popArgs(u32 count);

    // Registers: a DefineFunction2's own, else the four global ones
    Value reg(u8 index) const;
    void setReg(u8 index, Value value);

    // Variables by name or path ("a.b.c", "/a/b:c", "_root", "_parent", "this")
    // `holder`: the object the variable was found on (CallFunction's `this`), null for `this`, a
    // slash path or nothing found
    Value getVariable(const std::string& path, Object** holder = nullptr);
    void setVariable(const std::string& path, const Value& value);
    void defineLocal(const std::string& name, const Value& value);
    Value resolve(const std::string& name, Object** holder = nullptr);

    // A path from `start` to an object (Ruffle's resolve_target_path)
    Object* resolveTargetPath(Object* start, std::string path, bool firstElement, bool handleThis);

    // A display object from a value: a clip object, or a path from `start`
    DisplayObject* targetDisplayObject(DisplayObject* start, const Value& target, bool allowEmpty);
    bool inLocalScope() const;

    // The clips the code acts on
    DisplayObject* baseDisplay() const;
    DisplayObject* targetDisplay() const;  // SetTarget's, else the base
    DisplayObject* targetOrRoot() const;
    MovieClip* targetMovieClip() const;
    Object* rootObject() const;
    void setTarget(const std::string& target);
    void setTargetClip(StageObject* clip);
    bool baseClipGone() const;

    // Calls through the runtime, with a trace when ZD_FIRE_TRACE is 2
    Value callValue(const Value& callee, const Value& thisVal, Args args, u8 depth, const std::string& name);
    Value callMethodOn(const Value& objectVal, const std::string& name, Args args);

    Value defineFunction(std::span<const u8> payload, std::span<const u8> body, bool v2);

    Runtime& runtime_;
    Scope* scope_;
    Value this_;
    StageObject* baseClip_;
    StageObject* targetClip_;
    u8 swfVersion_;
    std::shared_ptr<const ConstantPool> pool_;
    Value* registers_;
    u32 registerCount_;
    std::vector<Value> stack_;
};

}  // namespace LyN::FIRe::ActionScript
