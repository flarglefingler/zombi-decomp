// Activation: one running piece of ActionScript and the action dispatcher (FIRe's is 0xB201F0).
// It holds the entry points that start code (a clip's frame script or event, a script function's call), the stack,
// registers and variable lookup of one activation, and `run`, the AVM1 interpreter that executes the action opcodes
// of SWF 3 to 8 (docs/formats/fire.md 8.5). `run` is one switch over the opcodes and stays whole: it is a documented
// giant (see the comment above it).
// Specified by docs/formats/fire.md 8.x; the comments below carry the evidence (0x... addresses of the exe, [V] / [I]).

#include "FIRe/ActionScript/Activation.h"

#include <cmath>
#include <cstring>

#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/Builtins/movie_clip_methods.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "Gear/Logging/Trace.h"

namespace LyN::FIRe::ActionScript {

namespace {

// Flash's recursion limit (256 nested calls) [I: FIRe's isn't traced]
constexpr u32 kMaxCallDepth = 256;

// The runtime's four global registers (Runtime::globalRegisters), the ones code outside a DefineFunction2 uses
constexpr u32 kGlobalRegisterCount = 4;

// The first action code with a payload: from 0x80 up an action is followed by a u16 length and that many bytes
constexpr u8 kFirstActionWithPayload = 0x80;

// Little-endian assembly of the reader's integers (SWF is little-endian)
constexpr unsigned kBitsPerByte = 8;

// A double in a Push is stored as its two 32-bit halves swapped (the high word second)
constexpr unsigned kUpperHalfShift = 32;

// GotoFrame2's flags byte
constexpr u8 kGotoFrame2Play = 1;  // bit 0: play after the jump
constexpr u8 kGotoFrame2SceneBias = 2;  // bit 1: a u16 scene bias follows

// Bit shifts take their count modulo 32 (Flash's)
constexpr i32 kShiftCountMask = 31;

// SWF versions that change an action's result
constexpr u8 kFirstSwfWithSignedShift = 8;  // BitURShift's result is signed in SWF 8 and 9 (Flash's)
constexpr u8 kLastSwfWithSignedShift = 9;
constexpr u8 kFirstSwfWithInterfaces = 7;  // ImplementsOp does something from SWF 7

// InitObject / InitArray: a count past the biggest i32 gives undefined (Ruffle's)
constexpr f64 kMaxInitCount = 2147483647.0;

// StartDrag's optional constraint rectangle: left, top, right, bottom
constexpr int kStartDragConstraintValues = 4;

// DefineFunction / DefineFunction2: the record ends with the body's size as a u16
constexpr size_t kBodySizeFieldBytes = 2;

// resolveTargetPath: the parent segment ".." and its length
constexpr const char* kParentSegment = "..";
constexpr size_t kParentSegmentLength = 2;

// Reads the little-endian fields of an action's payload; `ok` goes false at the first read past the end
struct Reader {
    std::span<const u8> data;
    size_t position = 0;
    bool ok = true;

    u8 readU8() {
        if (position + sizeof(u8) > data.size()) {
            ok = false;
            return 0;
        }

        return data[position++];
    }

    u16 readU16() {
        if (position + sizeof(u16) > data.size()) {
            ok = false;
            return 0;
        }

        const u16 value = u16(data[position] | data[position + 1] << kBitsPerByte);
        position += sizeof(u16);
        return value;
    }

    u32 readU32() {
        if (position + sizeof(u32) > data.size()) {
            ok = false;
            return 0;
        }

        const u32 value = u32(data[position]) | u32(data[position + 1]) << kBitsPerByte |
                          u32(data[position + 2]) << (2 * kBitsPerByte) | u32(data[position + 3]) << (3 * kBitsPerByte);
        position += sizeof(u32);
        return value;
    }

    // A zero-terminated string; one with no terminator in the payload is an error
    std::string readCString() {
        size_t end = position;
        while (end < data.size() && data[end]) end++;
        if (end >= data.size()) {
            ok = false;
            position = data.size();
            return {};
        }

        std::string text(reinterpret_cast<const char*>(data.data() + position), end - position);
        position = end + 1;
        return text;
    }
};

// A value as the traces show it
std::string describe(Runtime& runtime, const Value& value) {
    switch (value.type()) {
        case Value::Type::Undefined:
            return "undefined";
        case Value::Type::Null:
            return "null";
        case Value::Type::Boolean:
            return value.boolean() ? "true" : "false";
        case Value::Type::Number:
            return numberToString(value.number());
        case Value::Type::String:
            return "\"" + value.string() + "\"";
        case Value::Type::Object: {
            Object* object = value.object();
            if (object->cls() == Object::Class::Stage) {
                DisplayObject* display = static_cast<StageObject*>(object)->display();
                return display ? "[" + displayPath(*display) + "]" : "[removed clip]";
            }

            return object->isFunction() ? "[function]" : "[object]";
        }
    }

    return "?";
}

// The `this` of the script running now, else _global (Ruffle's from_nothing)
Value callerThisOrGlobal(Runtime& runtime) {
    return runtime.currentThis ? *runtime.currentThis : Value(runtime.global());
}

}  // namespace

Activation::Activation(Runtime& runtime, Scope* scope, Value thisVal, StageObject* baseClip, u8 swfVersion,
                       std::shared_ptr<const ConstantPool> pool, Value* registers, u32 registerCount)
    : runtime_(runtime), scope_(scope), this_(std::move(thisVal)), baseClip_(baseClip), targetClip_(baseClip),
      swfVersion_(swfVersion), pool_(std::move(pool)), registers_(registers), registerCount_(registerCount) {}

void Activation::runClipCode(Runtime& runtime, StageObject* clip, std::span<const u8> code, const char* what) {
    if (!clip || !clip->display()) return;

    Scope* global = runtime.heap().make<Scope>(nullptr, Scope::Kind::Global, runtime.global());
    Scope* scope = runtime.heap().make<Scope>(global, Scope::Kind::Target, clip);

    if (runtime.traceLevel() >= 2)
        Gear::trace(Gear::Channel::FireScript, "fire as: %s on %s\n", what, displayPath(*clip->display()).c_str());

    Activation activation(runtime, scope, Value(clip), clip, runtime.swfVersion(), runtime.constantPool,
                          runtime.globalRegisters, kGlobalRegisterCount);
    const Value* callerThis = runtime.currentThis;

    runtime.currentThis = &activation.this_;
    runtime.callDepth++;

    activation.run(code);

    runtime.callDepth--;
    runtime.currentThis = callerThis;
}

// Ruffle's Avm1Function::exec (core/src/avm1/function.rs, MIT): a closure (SWF 6+) over the scope
// it was defined in, with a new local scope; registers preloaded in order from 1 (this,
// arguments, super, _root, _parent, _global) by DefineFunction2's flags; the arguments in their
// registers or as locals
Value Activation::runFunction(Runtime& runtime, ScriptFunction& scriptFunction, const Value& thisVal, Args args,
                              u8 depth) {
    if (runtime.callDepth >= kMaxCallDepth) {
        runtime.error("call depth past %u", kMaxCallDepth);
        return Value();
    }

    const FunctionCode& code = scriptFunction.code();

    // The clip the function belongs to; one that is gone falls back to `this` if it is a clip, else the root
    StageObject* base = scriptFunction.baseClip();
    if (!base || !base->display()) {
        Object* thisObject = thisVal.object();
        base =
            thisObject && thisObject->cls() == Object::Class::Stage && static_cast<StageObject*>(thisObject)->display()
                ? static_cast<StageObject*>(thisObject)
                : runtime.objectFor(runtime.host().root());
    }

    Object* locals = runtime.heap().make<Object>();
    Scope* scope = runtime.heap().make<Scope>(scriptFunction.scope(), Scope::Kind::Local, locals);
    std::vector<Value> registers(code.registerCount);

    // A function that preloads or suppresses `this` reads its caller's by name (Ruffle's
    // is_this_inherited, MIT; [I] with no script running, _global, as Ruffle's from_nothing)
    const u16 flags = code.flags;
    const bool thisIsInherited = flags & (FunctionCode::kPreloadThis | FunctionCode::kSuppressThis);
    const Value localThis = !thisIsInherited ? thisVal : callerThisOrGlobal(runtime);
    Activation activation(runtime, scope, localThis, base, scriptFunction.swfVersion(), scriptFunction.pool(),
                          code.v2 ? registers.data() : runtime.globalRegisters,
                          code.v2 ? code.registerCount : kGlobalRegisterCount);
    u8 nextRegister = 1;

    // DefineFunction2 puts each preloaded value in the next register, from 1; past the register count it is dropped
    auto preload = [&](const Value& preloaded) {
        if (nextRegister < registers.size()) registers[nextRegister] = preloaded;
        nextRegister++;
    };

    if (flags & FunctionCode::kPreloadThis) preload(flags & FunctionCode::kSuppressThis ? Value() : thisVal);

    if (!(flags & FunctionCode::kSuppressArguments) || (flags & FunctionCode::kPreloadArguments)) {
        ArrayObject* arguments = runtime.makeArray(args);
        arguments->define("callee", Value(static_cast<Object*>(&scriptFunction)), kDontEnum);
        arguments->define("caller",
                          runtime.currentCallee ? Value(static_cast<Object*>(runtime.currentCallee)) : Value::null(),
                          kDontEnum);

        if (flags & FunctionCode::kPreloadArguments)
            preload(Value(static_cast<Object*>(arguments)));
        else
            locals->define("arguments", Value(static_cast<Object*>(arguments)));
    }

    if ((flags & FunctionCode::kPreloadSuper) || !(flags & FunctionCode::kSuppressSuper)) {
        Object* thisObject = thisVal.object();
        Object* superObject = thisObject && !(flags & FunctionCode::kSuppressSuper)
                                  ? runtime.heap().make<SuperObject>(runtime, thisObject, depth)
                                  : nullptr;

        if (flags & FunctionCode::kPreloadSuper)
            preload(superObject ? Value(superObject) : Value());
        else if (superObject)
            locals->define("super", Value(superObject));
    }

    if (flags & FunctionCode::kPreloadRoot) preload(objectOf(runtime, rootOf(base->display())));

    if (flags & FunctionCode::kPreloadParent) {
        // a root has no _parent: nothing is preloaded, and _global takes its register (Flash's)
        if (DisplayObject* parent = base->display()->parent()) preload(objectOf(runtime, parent));
    }

    if (flags & FunctionCode::kPreloadGlobal) preload(Value(runtime.global()));

    // The declared parameters: a register of their own (DefineFunction2) or a named local
    for (size_t i = 0; i < code.params.size(); i++) {
        const FunctionCode::Param& param = code.params[i];
        const Value& argument = arg(args, i);

        if (param.reg) {
            if (code.v2 && param.reg < registers.size()) registers[param.reg] = argument;
        } else {
            locals->define(param.name, argument);
        }
    }

    if (runtime.traceLevel() >= 2)
        Gear::trace(Gear::Channel::FireScript, "fire as: call %s(%zu args)\n",
                    code.name.empty() ? "<anonymous>" : code.name.c_str(), args.size());

    ScriptFunction* callerCallee = runtime.currentCallee;
    const Value* callerThis = runtime.currentThis;
    runtime.currentCallee = &scriptFunction;
    runtime.currentThis = &activation.this_;
    runtime.callDepth++;

    const Value result = activation.run(code.code);

    runtime.callDepth--;
    runtime.currentCallee = callerCallee;
    runtime.currentThis = callerThis;

    return result;
}

Value Activation::pop() {
    if (stack_.empty()) return Value();

    Value top = std::move(stack_.back());
    stack_.pop_back();
    return top;
}

std::vector<Value> Activation::popArgs(u32 count) {
    std::vector<Value> args;
    count = std::min<u32>(count, u32(stack_.size()));
    args.reserve(count);

    for (u32 i = 0; i < count; i++) args.push_back(pop());

    return args;
}

// A function's own registers (no fall-back to the global ones: Flash Player up to 10), else the
// four global ones
Value Activation::reg(u8 index) const { return index < registerCount_ ? registers_[index] : Value(); }

void Activation::setReg(u8 index, Value value) {
    if (index < registerCount_) registers_[index] = std::move(value);
}

DisplayObject* Activation::baseDisplay() const { return baseClip_ ? baseClip_->display() : nullptr; }

DisplayObject* Activation::targetDisplay() const { return targetClip_ ? targetClip_->display() : nullptr; }

DisplayObject* Activation::targetOrRoot() const {
    if (DisplayObject* target = targetDisplay()) return target;
    if (DisplayObject* base = baseDisplay()) return rootOf(base);

    return &runtime_.host().root();
}

MovieClip* Activation::targetMovieClip() const {
    DisplayObject* target = targetDisplay();
    return target && target->kind() == DisplayObject::Kind::MovieClip ? static_cast<MovieClip*>(target) : nullptr;
}

Object* Activation::rootObject() const { return objectOf(runtime_, rootOf(targetOrRoot())).object(); }

bool Activation::baseClipGone() const { return baseClip_ && !baseClip_->display(); }

bool Activation::inLocalScope() const {
    for (Scope* scope = scope_; scope; scope = scope->parent()) {
        if (scope->kind() == Scope::Kind::Local) return true;
        if (scope->kind() == Scope::Kind::Target) return false;
    }

    return false;
}

// Ruffle's resolve_target_path (core/src/avm1/activation.rs, MIT): "/a/b" from the root, "a.b"
// and "a:b" (SWF 5+) from `start`, ".." for the parent, `this`, `_root` and `_levelN` first
Object* Activation::resolveTargetPath(Object* start, std::string path, bool firstElement, bool handleThis) {
    if (path.empty()) return start;

    Object* object = start;
    bool slash = false;

    if (path[0] == '/') {
        path.erase(0, 1);
        firstElement = false;
        object = rootObject();
        slash = true;
    }

    while (!path.empty() && object) {
        while (!path.empty() && path[0] == ':') path.erase(0, 1);
        if (path.empty()) break;

        Value next;
        const bool isParentSegment = path.compare(0, kParentSegmentLength, kParentSegment) == 0 &&
                                     (path.size() == kParentSegmentLength || path[kParentSegmentLength] == '/' ||
                                      path[kParentSegmentLength] == ':' || path[kParentSegmentLength] == '.');

        if (isParentSegment) {
            if (path.size() > kParentSegmentLength && path[kParentSegmentLength] == '/') slash = true;

            path = path.size() > kParentSegmentLength + 1 ? path.substr(kParentSegmentLength + 1) : "";

            DisplayObject* display =
                object->cls() == Object::Class::Stage ? static_cast<StageObject*>(object)->display() : nullptr;
            if (!display || !display->parent()) return nullptr;

            next = objectOf(runtime_, display->parent());
        } else {
            // The segment ends at a ':' , at a '.' (not in a slash path) or at a '/'
            size_t nameEnd = 0;
            while (nameEnd < path.size()) {
                const char character = path[nameEnd];
                if (character == ':' || (character == '.' && !slash)) break;
                if (character == '/') {
                    slash = true;
                    break;
                }

                nameEnd++;
            }

            const std::string name = path.substr(0, nameEnd);
            path = nameEnd + 1 <= path.size() ? path.substr(nameEnd + 1) : "";

            if (handleThis && name == "this") {
                next = this_;
            } else if (firstElement && name == "_root") {
                next = Value(rootObject());
            } else if (firstElement && (name == "_level0" || name == "_flash0")) {
                next = Value(rootObject());
            } else {
                DisplayObject* display =
                    object->cls() == Object::Class::Stage ? static_cast<StageObject*>(object)->display() : nullptr;

                if (DisplayObject* child = display ? childNamed(display, name) : nullptr)
                    next = objectOf(runtime_, child);
                else
                    next = object->get(runtime_, name);
            }
        }

        firstElement = false;
        object = next.object();
        if (!object) return nullptr;
    }

    return object;
}

DisplayObject* Activation::targetDisplayObject(DisplayObject* start, const Value& target, bool allowEmpty) {
    if (Object* targetObject = target.object())
        if (targetObject->cls() == Object::Class::Stage) return static_cast<StageObject*>(targetObject)->display();

    const std::string path = runtime_.toString(target);
    if (!allowEmpty && path.empty()) return nullptr;

    Object* from = objectOf(runtime_, start).object();
    Object* resolved = from ? resolveTargetPath(from, path, true, false) : nullptr;

    return resolved && resolved->cls() == Object::Class::Stage ? static_cast<StageObject*>(resolved)->display()
                                                               : nullptr;
}

Value Activation::resolve(const std::string& name, Object** holder) {
    if (holder) *holder = nullptr;
    if (name == "this") return this_;

    Object* removedFallback = objectOf(runtime_, targetOrRoot()).object();
    return scope_->resolve(runtime_, name, holder, removedFallback);
}

// Ruffle's get_variable (MIT): "path.var" / "path:var" resolved from each scope's object; a slash
// path to a clip; else a name through the scope chain
Value Activation::getVariable(const std::string& path, Object** holder) {
    if (holder) *holder = nullptr;

    const size_t separator = path.find_last_of(":.");
    if (separator != std::string::npos) {
        const std::string objectPath = path.substr(0, separator);
        const std::string variable = path.substr(separator + 1);
        if (objectPath.empty()) return Value();

        for (Scope* scope = scope_; scope; scope = scope->parent()) {
            if (Object* object = resolveTargetPath(scope->object(), objectPath, true, true)) {
                if (object->has(runtime_, variable)) {
                    if (holder) *holder = object;
                    return object->get(runtime_, variable);
                }
            }
        }

        return Value();
    }

    if (path.find('/') != std::string::npos) {
        for (Scope* scope = scope_; scope; scope = scope->parent())
            if (Object* object = resolveTargetPath(scope->object(), path, false, false)) return Value(object);
    }

    return resolve(path, holder);
}

void Activation::setVariable(const std::string& path, const Value& value) {
    if (path.empty()) return;
    if (path == "this") {
        this_ = value;
        return;
    }

    const size_t separator = path.find_last_of(":.");
    if (separator != std::string::npos) {
        const std::string objectPath = path.substr(0, separator);
        const std::string variable = path.substr(separator + 1);

        for (Scope* scope = scope_; scope; scope = scope->parent()) {
            if (Object* object = resolveTargetPath(scope->object(), objectPath, true, true)) {
                object->set(runtime_, variable, value);
                return;
            }
        }

        return;
    }

    scope_->set(runtime_, path, value, objectOf(runtime_, targetOrRoot()).object());
}

void Activation::defineLocal(const std::string& name, const Value& value) {
    if (!inLocalScope() && name.find_first_of(":.") != std::string::npos)
        setVariable(name, value);
    else
        scope_->defineLocal(runtime_, name, value);
}

void Activation::setTargetClip(StageObject* clip) {
    targetClip_ = clip && clip->display() ? clip : nullptr;
    Object* scopeObject = objectOf(runtime_, targetOrRoot()).object();
    scope_ = Scope::withTarget(runtime_, scope_, scopeObject);
}

void Activation::setTarget(const std::string& target) {
    DisplayObject* base = baseDisplay();
    StageObject* clip = nullptr;

    if (target.empty()) {
        clip = baseClip_;
    } else if (base) {
        Object* resolved = resolveTargetPath(objectOf(runtime_, base).object(), target, true, false);
        if (resolved && resolved->cls() == Object::Class::Stage) clip = static_cast<StageObject*>(resolved);
    }

    setTargetClip(clip);
}

Value Activation::callValue(const Value& callee, const Value& thisVal, Args args, u8 depth, const std::string& name) {
    // `super(args)` called by name (CallFunction "super"): the constructor above (Ruffle's
    // SuperObject::call)
    if (callee.object() && callee.object()->cls() == Object::Class::Super)
        return static_cast<SuperObject*>(callee.object())->construct(runtime_, args);

    Function* function = callee.object() ? callee.object()->asFunction() : nullptr;
    if (!function) {
        if (runtime_.traceLevel() >= 2)
            Gear::trace(Gear::Channel::FireScript, "fire as: %s is not a function\n", name.c_str());
        return Value();
    }

    if (runtime_.traceLevel() >= 2 && function->cls() == Object::Class::Function &&
        !dynamic_cast<ScriptFunction*>(function))
        Gear::trace(Gear::Channel::FireScript, "fire as: native %s(%zu args)\n", name.c_str(), args.size());

    return function->call(runtime_, thisVal, args, depth);
}

Value Activation::callMethodOn(const Value& objectVal, const std::string& name, Args args) {
    if (objectVal.isNullish()) return Value();

    Object* object = runtime_.toObject(objectVal);
    if (!object) return Value();

    if (object->cls() == Object::Class::Super) {
        SuperObject* superObject = static_cast<SuperObject*>(object);
        return name.empty() ? superObject->construct(runtime_, args) : superObject->callMethod(runtime_, name, args);
    }

    if (name.empty()) return callValue(Value(object), Value(), args, 0, "<anonymous>");

    Value method;
    u8 depth = 0;
    const Value thisVal(object);

    if (!object->find(runtime_, name, thisVal, method, depth, true)) {
        if (runtime_.traceLevel() >= 2)
            Gear::trace(Gear::Channel::FireScript, "fire as: no method %s on %s\n", name.c_str(),
                        describe(runtime_, objectVal).c_str());
        return Value();
    }

    return callValue(method, thisVal, args, std::max<u8>(depth, 1), name);
}

// DefineFunction (v1) / DefineFunction2: a function object whose `prototype` is a new object
// with `constructor` (Ruffle's action_define_function); named, it's defined as a local, else pushed
Value Activation::defineFunction(std::span<const u8> payload, std::span<const u8> body, bool v2) {
    Reader reader{payload};
    auto code = std::make_shared<FunctionCode>();
    code->name = reader.readCString();

    const u16 paramCount = reader.readU16();
    code->v2 = v2;

    if (v2) {
        code->registerCount = reader.readU8();
        code->flags = reader.readU16();

        for (u16 i = 0; i < paramCount; i++) {
            FunctionCode::Param param;
            param.reg = reader.readU8();
            param.name = reader.readCString();
            code->params.push_back(std::move(param));
        }
    } else {
        for (u16 i = 0; i < paramCount; i++) code->params.push_back({0, reader.readCString()});
    }

    code->code = body;

    StageObject* base = baseClip_;
    auto* function = runtime_.heap().make<ScriptFunction>(Value(runtime_.classes().functionProto), code, scope_, pool_,
                                                          base, swfVersion_);
    Object* prototype = runtime_.makeObject();

    prototype->define("constructor", Value(static_cast<Object*>(function)), kDontEnum);
    function->define("prototype", Value(prototype), kDontEnum | kDontDelete);

    const Value functionValue(static_cast<Object*>(function));
    if (!code->name.empty()) {
        defineLocal(code->name, functionValue);
        return Value();
    }

    return functionValue;
}

// The action dispatcher (FIRe's 0xB201F0): one pass over the code, one switch over the opcodes, grouped as the
// SWF specification groups them. Giant function left whole on purpose: it is a switch of about 100 opcodes, and
// cutting even one arm out (Push into its own function) made the compiler outline it and lay the rest out
// differently (the asm compare said `run` differs), so the object code would not stay equal.
// In the arms, `right` is the operand popped first (the top of the stack) and `left` the one below it.
Value Activation::run(std::span<const u8> code) {
    size_t programCounter = 0;

    while (programCounter < code.size()) {
        const size_t actionStart = programCounter;
        const u8 opcode = code[programCounter++];
        coverage().actions[opcode]++;

        // An action from 0x80 up has a u16 length and a payload; the others have none
        std::span<const u8> payload;
        if (opcode >= kFirstActionWithPayload) {
            if (programCounter + 2 > code.size()) break;

            const u16 length = u16(code[programCounter] | code[programCounter + 1] << kBitsPerByte);
            programCounter += 2;

            if (programCounter + length > code.size()) {
                runtime_.error("action %#x at %zu runs past its block", opcode, actionStart);
                break;
            }

            payload = code.subspan(programCounter, length);
            programCounter += length;
        }

        if (runtime_.traceLevel() >= 1) {
            std::string top = stack_.empty() ? "" : describe(runtime_, stack_.back());
            Gear::trace(Gear::Channel::FireScript, "fire as: %05zx %s%s%s\n", actionStart, actionName(opcode),
                        stack_.empty() ? "" : "  top=", top.c_str());
        }

        switch (opcode) {
            case 0x00:  // End
                return Value();

            // ---- SWF 3 timeline actions (on the target clip)
            case 0x04:  // NextFrame
                if (MovieClip* clip = targetMovieClip()) nextFrame(runtime_, *clip);
                break;
            case 0x05:  // PreviousFrame
                if (MovieClip* clip = targetMovieClip()) prevFrame(runtime_, *clip);
                break;
            case 0x06:  // Play
                if (MovieClip* clip = targetMovieClip()) clip->play();
                break;
            case 0x07:  // Stop
                if (MovieClip* clip = targetMovieClip()) clip->stop();
                break;
            case 0x08:  // ToggleQuality: the quality isn't the scripts' to change in FIRe [I]
            case 0x09:  // StopSounds: no sounds in the movies
                break;
            case 0x81: {  // GotoFrame: u16 frame (0-based), stopping
                Reader reader{payload};
                const u16 frame = reader.readU16();

                if (MovieClip* clip = targetMovieClip()) {
                    clip->stop();
                    gotoFrameNumber(runtime_, *clip, i32(frame) + 1);
                }

                break;
            }
            case 0x8C: {  // GoToLabel: stop and goto, if the label is there (0xB201F0's 0x8C)
                Reader reader{payload};
                const std::string label = reader.readCString();

                if (MovieClip* clip = targetMovieClip()) {
                    if (clip->labelFrame(label)) clip->stop();
                    gotoLabel(runtime_, *clip, label);
                }

                break;
            }
            case 0x9F: {  // GotoFrame2: flags (bit 0 play, bit 1 scene bias), u16 bias; the frame popped
                Reader reader{payload};
                const u8 flags = reader.readU8();
                const u16 sceneBias = (flags & kGotoFrame2SceneBias) ? reader.readU16() : 0;
                const Value frame = pop();

                if (MovieClip* clip = targetMovieClip())
                    gotoFrameValue(runtime_, *clip, frame, flags & kGotoFrame2Play, sceneBias);
                break;
            }
            case 0x8A: {  // WaitForFrame: every frame is loaded
                break;
            }
            case 0x8D:  // WaitForFrame2
                pop();
                break;
            case 0x8B: {  // SetTarget
                Reader reader{payload};
                setTarget(reader.readCString());
                break;
            }
            case 0x20: {  // SetTarget2
                const Value target = pop();

                if (baseClipGone()) {
                    targetClip_ = nullptr;
                } else if (target.isUndefined()) {
                    setTargetClip(nullptr);  // SWF 7+: no target
                } else {
                    setTarget(runtime_.toString(target));
                }

                break;
            }
            case 0x83:  // GetURL
            case 0x9A: {  // GetURL2 (pops the target and the URL)
                if (opcode == 0x9A) {  // GetURL2
                    pop();
                    pop();
                }

                runtime_.error("GetURL: loading isn't supported");
                break;
            }

            // ---- stack and arithmetic
            case 0x96: {  // Push: values, each with its type byte, to the end of the payload
                Reader reader{payload};

                while (reader.position < payload.size() && reader.ok) {
                    const u8 type = reader.readU8();

                    switch (type) {
                        case 0:  // a string
                            push(Value(reader.readCString()));
                            break;
                        case 1: {  // a float (32-bit)
                            const u32 bits = reader.readU32();
                            f32 number;
                            std::memcpy(&number, &bits, sizeof(number));
                            push(Value(f64(number)));

                            break;
                        }
                        case 2:  // null
                            push(Value::null());
                            break;
                        case 3:  // undefined
                            push(Value());
                            break;
                        case 4:  // a register
                            push(reg(reader.readU8()));
                            break;
                        case 5:  // a boolean
                            push(Value(reader.readU8() != 0));
                            break;
                        case 6: {  // a double: the two 32-bit halves swapped
                            const u64 high = reader.readU32();
                            const u64 low = reader.readU32();
                            const u64 bits = high << kUpperHalfShift | low;
                            f64 number;

                            std::memcpy(&number, &bits, sizeof(number));
                            push(Value(number));
                            break;
                        }
                        case 7:  // an integer (32-bit)
                            push(Value(f64(i32(reader.readU32()))));
                            break;
                        case 8:  // a constant-pool string, 8-bit index
                        case 9: {  // a constant-pool string, 16-bit index
                            const u16 poolIndex = type == 8 ? reader.readU8() : reader.readU16();

                            if (pool_ && poolIndex < pool_->size())
                                push(Value((*pool_)[poolIndex]));
                            else
                                push(Value());

                            break;
                        }
                        default:
                            runtime_.error("Push: value type %u", type);
                            reader.position = payload.size();
                            break;
                    }
                }

                break;
            }
            case 0x17:  // Pop
                pop();
                break;
            case 0x26: {  // Trace: FIRe pops the value and prints nothing (0xB201F0: case 0x26 is 0x17)
                const Value value = pop();

                if (runtime_.flashTrace)
                    runtime_.traceOutput(
                        value.isUndefined() ? "undefined" : runtime_.toString(value));  // (Flash: always "undefined")
                else if (runtime_.traceLevel() >= 1)
                    runtime_.traceOutput(value.isString() ? value.string() : describe(runtime_, value));

                break;
            }
            case 0x4C: {  // PushDuplicate
                const Value value = pop();
                push(value);
                push(value);
                break;
            }
            case 0x4D: {  // StackSwap
                const Value top = pop();
                const Value below = pop();

                push(top);
                push(below);
                break;
            }
            case 0x87: {  // StoreRegister: the value stays on the stack
                Reader reader{payload};
                const u8 index = reader.readU8();

                setReg(index, stack_.empty() ? Value() : stack_.back());
                break;
            }
            case 0x88: {  // ConstantPool: this code's and the runtime's (the next blocks start with it)
                Reader reader{payload};
                const u16 stringCount = reader.readU16();
                auto pool = std::make_shared<ConstantPool>();

                pool->reserve(stringCount);
                for (u16 i = 0; i < stringCount && reader.ok; i++) pool->push_back(reader.readCString());

                pool_ = pool;
                runtime_.constantPool = pool;

                break;
            }
            case 0x0A: {  // Add (SWF 4)
                const f64 right = runtime_.toNumber(pop());
                const f64 left = runtime_.toNumber(pop());

                push(Value(arith::add(left, right)));
                break;
            }
            case 0x0B: {  // Subtract
                const f64 right = runtime_.toNumber(pop());
                const f64 left = runtime_.toNumber(pop());

                push(Value(arith::subtract(left, right)));
                break;
            }
            case 0x0C: {  // Multiply
                const Value right = pop();
                const Value left = pop();

                push(Value(arith::multiply(runtime_.toNumber(left), runtime_.toNumber(right))));
                break;
            }
            case 0x0D: {  // Divide (SWF 5+: NaN or an infinity by zero)
                const f64 right = runtime_.toNumber(pop());
                const f64 left = runtime_.toNumber(pop());

                push(Value(arith::divide(left, right)));
                break;
            }
            case 0x3F: {  // Modulo
                const f64 right = runtime_.toNumber(pop());
                const f64 left = runtime_.toNumber(pop());

                push(Value(arith::modulo(left, right)));
                break;
            }
            case 0x47: {  // Add2
                const Value right = pop();
                const Value left = pop();

                push(add2(runtime_, left, right));
                break;
            }
            case 0x50:  // Increment
                push(Value(arith::add(runtime_.toNumber(pop()), 1.0)));

                break;
            case 0x51:  // Decrement
                push(Value(arith::subtract(runtime_.toNumber(pop()), 1.0)));
                break;
            case 0x4A:  // ToNumber
                push(Value(runtime_.toNumber(pop())));

                break;
            case 0x4B:  // ToString
                push(Value(runtime_.toString(pop())));
                break;
            case 0x18:  // ToInteger
                push(Value(runtime_.toInt32(pop())));

                break;
            case 0x60: {  // BitAnd
                const i32 right = runtime_.toInt32(pop());
                const i32 left = runtime_.toInt32(pop());

                push(Value(right & left));
                break;
            }
            case 0x61: {  // BitOr
                const i32 right = runtime_.toInt32(pop());
                const i32 left = runtime_.toInt32(pop());

                push(Value(right | left));
                break;
            }
            case 0x62: {  // BitXor
                const i32 right = runtime_.toInt32(pop());
                const i32 left = runtime_.toInt32(pop());

                push(Value(left ^ right));
                break;
            }
            case 0x63: {  // BitLShift
                const i32 shiftCount = runtime_.toInt32(pop()) & kShiftCountMask;
                const i32 operand = runtime_.toInt32(pop());

                push(Value(i32(u32(operand) << shiftCount)));
                break;
            }
            case 0x64: {  // BitRShift
                const u32 shiftCount = u32(runtime_.toInt32(pop())) & kShiftCountMask;
                const i32 operand = runtime_.toInt32(pop());

                push(Value(operand >> shiftCount));
                break;
            }
            case 0x65: {  // BitURShift: SWF 8's result is signed (Flash's)
                const u32 shiftCount = u32(runtime_.toInt32(pop())) & kShiftCountMask;
                const u32 operand = u32(runtime_.toInt32(pop()));
                const u32 shifted = operand >> shiftCount;

                push(swfVersion_ >= kFirstSwfWithSignedShift && swfVersion_ <= kLastSwfWithSignedShift
                         ? Value(i32(shifted))
                         : Value(shifted));
                break;
            }

            // ---- comparisons and logic
            case 0x0E: {  // Equals (SWF 4, numeric)
                const f64 right = runtime_.toNumber(pop());
                const f64 left = runtime_.toNumber(pop());

                push(Value(left == right));
                break;
            }
            case 0x0F: {  // Less (SWF 4, numeric)
                const f64 right = runtime_.toNumber(pop());
                const f64 left = runtime_.toNumber(pop());

                push(Value(left < right));
                break;
            }
            case 0x10: {  // And
                const bool right = runtime_.toBoolean(pop());
                const bool left = runtime_.toBoolean(pop());

                push(Value(left && right));
                break;
            }
            case 0x11: {  // Or
                const bool right = runtime_.toBoolean(pop());
                const bool left = runtime_.toBoolean(pop());

                push(Value(left || right));
                break;
            }
            case 0x12:  // Not
                push(Value(!runtime_.toBoolean(pop())));

                break;
            case 0x49: {  // Equals2
                const Value right = pop();
                const Value left = pop();

                push(Value(abstractEquals(runtime_, left, right)));
                break;
            }
            case 0x66: {  // StrictEquals
                const Value right = pop();
                const Value left = pop();

                push(Value(strictEquals(right, left)));
                break;
            }
            case 0x48: {  // Less2
                const Value right = pop();
                const Value left = pop();

                push(abstractLess(runtime_, left, right));
                break;
            }
            case 0x67: {  // Greater
                const Value right = pop();
                const Value left = pop();

                push(abstractLess(runtime_, right, left));
                break;
            }

            // ---- SWF 4 strings (UTF-16 code units in SWF 6+)
            case 0x13: {  // StringEquals
                const std::string right = runtime_.toString(pop());
                const std::string left = runtime_.toString(pop());

                push(Value(left == right));
                break;
            }
            case 0x29: {  // StringLess
                const std::string right = runtime_.toString(pop());
                const std::string left = runtime_.toString(pop());

                push(Value(toUtf16(left) < toUtf16(right)));
                break;
            }
            case 0x68: {  // StringGreater
                const std::string right = runtime_.toString(pop());
                const std::string left = runtime_.toString(pop());

                push(Value(toUtf16(left) > toUtf16(right)));
                break;
            }
            case 0x21: {  // StringAdd
                const std::string right = runtime_.toString(pop());
                const std::string left = runtime_.toString(pop());

                push(Value(left + right));
                break;
            }
            case 0x14:  // StringLength
            case 0x31: {  // MBStringLength
                push(Value(f64(toUtf16(runtime_.toString(pop())).size())));
                break;
            }
            case 0x15:  // StringExtract
            case 0x35: {  // MBStringExtract
                const i32 length = runtime_.toInt32(pop());
                const i32 startIndex = runtime_.toInt32(pop());
                const std::u16string text = toUtf16(runtime_.toString(pop()));
                const size_t from = startIndex >= 1 ? size_t(startIndex - 1) : 0;
                size_t end = text.size();

                if (length >= 0 && from + size_t(length) <= text.size()) end = from + size_t(length);

                push(Value(toUtf8(text.substr(std::min(from, end), end - std::min(from, end)))));
                break;
            }
            case 0x32:  // CharToAscii
            case 0x36: {  // MBCharToAscii
                const std::u16string text = toUtf16(runtime_.toString(pop()));

                push(Value(f64(text.empty() ? 0 : text[0])));
                break;
            }
            case 0x33:  // AsciiToChar
            case 0x37: {  // MBAsciiToChar
                const u16 character = u16(runtime_.toInt32(pop()));

                push(Value(character ? toUtf8(char16_t(character)) : std::string()));
                break;
            }

            // ---- control flow
            case 0x99: {  // Jump
                Reader reader{payload};
                const i16 branchOffset = i16(reader.readU16());

                programCounter = size_t(i64(programCounter) + branchOffset);
                break;
            }
            case 0x9D: {  // If
                Reader reader{payload};
                const i16 branchOffset = i16(reader.readU16());

                if (runtime_.toBoolean(pop())) programCounter = size_t(i64(programCounter) + branchOffset);
                break;
            }
            case 0x9E: {  // Call: a frame's actions
                pop();
                runtime_.error("Call (a frame's actions) isn't supported");
                break;
            }
            case 0x3E:  // Return
                return pop();

            // ---- variables
            case 0x1C: {  // GetVariable
                const std::string name = runtime_.toString(pop());

                push(getVariable(name));
                break;
            }
            case 0x1D: {  // SetVariable
                const Value value = pop();
                const std::string name = runtime_.toString(pop());

                setVariable(name, value);
                break;
            }
            case 0x3C: {  // DefineLocal
                const Value value = pop();
                const std::string name = runtime_.toString(pop());

                defineLocal(name, value);
                break;
            }
            case 0x41: {  // DefineLocal2: undefined unless it exists
                const std::string name = runtime_.toString(pop());

                if (!inLocalScope() && name.find_first_of(":.") != std::string::npos) {
                    if (getVariable(name).isUndefined()) setVariable(name, Value());
                } else if (!scope_->object()->has(runtime_, name)) {
                    scope_->defineLocal(runtime_, name, Value());
                }

                break;
            }
            case 0x3A: {  // Delete
                const std::string name = runtime_.toString(pop());
                const Value objectValue = pop();
                Object* target = objectValue.object();

                push(Value(target ? target->remove(runtime_, name) : false));
                break;
            }
            case 0x3B: {  // Delete2
                const std::string name = runtime_.toString(pop());
                bool done = false;
                const size_t separator = name.find_last_of(":.");

                if (separator != std::string::npos) {
                    if (Object* owner = getVariable(name.substr(0, separator)).object())
                        done = owner->remove(runtime_, name.substr(separator + 1));
                } else {
                    done = scope_->remove(runtime_, name);
                }

                push(Value(done));
                break;
            }

            // ---- objects
            case 0x4E: {  // GetMember
                const std::string name = runtime_.toString(pop());
                const Value objectValue = pop();
                Object* object = runtime_.toObject(objectValue);

                push(object ? object->get(runtime_, name) : Value());
                break;
            }
            case 0x4F: {  // SetMember
                const Value value = pop();
                const std::string name = runtime_.toString(pop());
                const Value objectValue = pop();

                if (Object* object = objectValue.object()) object->set(runtime_, name, value);
                break;
            }
            case 0x43: {  // InitObject: count, then (value, name) pairs from the top
                const f64 count = runtime_.toNumber(pop());
                if (count < 0 || count > kMaxInitCount) {
                    push(Value());
                    break;
                }

                Object* object = runtime_.makeObject();
                for (i32 i = 0; i < i32(count); i++) {
                    const Value value = pop();
                    const std::string name = runtime_.toString(pop());

                    object->set(runtime_, name, value);
                }

                push(Value(object));
                break;
            }
            case 0x42: {  // InitArray: count, then the elements from the top (element 0 first)
                const f64 count = runtime_.toNumber(pop());
                if (count < 0 || count > kMaxInitCount) {
                    push(Value());
                    break;
                }

                std::vector<Value> elements;
                for (i32 i = 0; i < i32(count); i++) elements.push_back(pop());

                push(Value(static_cast<Object*>(runtime_.makeArray(elements))));
                break;
            }
            case 0x44:  // TypeOf
                push(Value(runtime_.typeOf(pop())));
                break;
            case 0x54: {  // InstanceOf
                const Value constructor = pop();
                const Value object = pop();

                push(Value(instanceOf(runtime_, object, constructor)));
                break;
            }
            case 0x2B: {  // CastOp: the object if it's an instance, else null
                const Value object = pop();
                const Value constructor = pop();

                push(instanceOf(runtime_, object, constructor) ? object : Value::null());
                break;
            }
            case 0x2C: {  // ImplementsOp: the interfaces' prototypes on the constructor's
                // (instanceof follows them; SWF 7+; a count that's an object is 0, primitives
                // aren't made objects: Ruffle's action_implements_op, MIT)
                Object* constructor = pop().object();
                const Value countValue = pop();
                const i32 count = countValue.isObject() ? 0 : runtime_.toInt32(countValue);
                const i32 interfaceCount = std::min<i32>(std::max(count, 0), i32(stack_.size()));

                if (interfaceCount <= 0) break;

                std::vector<Object*> interfaces;
                for (i32 i = 0; i < interfaceCount; i++)
                    if (Object* prototype = ownPrototype(runtime_, pop().object())) interfaces.push_back(prototype);

                if (runtime_.swfVersion() >= kFirstSwfWithInterfaces)
                    if (Object* prototype = ownPrototype(runtime_, constructor))
                        prototype->interfaces() = std::move(interfaces);

                break;
            }
            case 0x69: {  // Extends
                const Value superclass = pop();
                const Value subclass = pop();
                Object* superObject = superclass.object();
                Object* subObject = subclass.object();

                if (!superObject || !subObject) break;

                Object* prototype = runtime_.heap().make<Object>(superObject->get(runtime_, "prototype"));
                prototype->define("constructor", superclass, kDontEnum);
                prototype->define("__constructor__", superclass, kDontEnum);
                subObject->set(runtime_, "prototype", Value(prototype));

                break;
            }
            case 0x46:  // Enumerate: a variable's name
            case 0x55: {  // Enumerate2: an object
                const Value enumerated =
                    opcode == 0x46 ? getVariable(runtime_.toString(pop())) : pop();  // 0x46: Enumerate, else Enumerate2
                push(Value());  // the end of the names

                if (Object* object = enumerated.object()) {
                    std::vector<std::string> keys = object->keys(runtime_);

                    if (coverage().enabled) {  // what the scripts enumerate (docs/open-traces: OT-0246)
                        // indexed by Object::Class
                        static const char* classDescriptions[] = {"an object",
                                                                  "a function",
                                                                  "an array",
                                                                  "a string object",
                                                                  "a number object",
                                                                  "a boolean object",
                                                                  "a clip or text field",
                                                                  "a super object",
                                                                  "a text format"};

                        noteEvent(object == runtime_.global()
                                      ? std::string("enumerate: _global")
                                      : std::string("enumerate: ") + classDescriptions[size_t(object->cls())]);
                    }

                    for (size_t i = keys.size(); i-- > 0;) push(Value(keys[i]));
                }

                break;
            }
            case 0x45: {  // TargetPath
                const Value value = pop();
                Object* object = value.object();

                if (object && object->cls() == Object::Class::Stage && static_cast<StageObject*>(object)->display())
                    push(Value(displayPath(*static_cast<StageObject*>(object)->display())));
                else
                    push(Value());

                break;
            }

            // ---- calls
            case 0x3D: {  // CallFunction
                const std::string name = runtime_.toString(pop());
                const u32 argCount = u32(std::max(0, runtime_.toInt32(pop())));
                const std::vector<Value> args = popArgs(argCount);

                // `this` is the object the function was found on (a scope's), else the target
                // clip (Ruffle's call_with_default_this)
                Object* holder = nullptr;
                const Value callee = getVariable(name, &holder);

                push(callValue(callee, holder ? Value(holder) : objectOf(runtime_, targetOrRoot()), args, 0, name));
                if (baseClipGone()) return Value();

                break;
            }
            case 0x52: {  // CallMethod
                const Value nameValue = pop();
                const Value objectValue = pop();
                const u32 argCount = u32(std::max(0, runtime_.toInt32(pop())));
                const std::vector<Value> args = popArgs(argCount);
                const std::string name = nameValue.isUndefined() ? std::string() : runtime_.toString(nameValue);

                push(callMethodOn(objectValue, name, args));
                if (baseClipGone()) return Value();
                break;
            }
            case 0x40: {  // NewObject
                const std::string name = runtime_.toString(pop());
                const u32 argCount = u32(std::max(0, runtime_.toInt32(pop())));
                const std::vector<Value> args = popArgs(argCount);
                const Value constructorValue = resolve(name);
                Function* constructorFunction =
                    constructorValue.object() ? constructorValue.object()->asFunction() : nullptr;

                if (runtime_.traceLevel() >= 2)
                    Gear::trace(Gear::Channel::FireScript, "fire as: new %s\n", name.c_str());

                push(constructorFunction ? constructorFunction->construct(runtime_, args) : Value());
                if (!constructorFunction) runtime_.error("new %s: not a constructor", name.c_str());
                if (baseClipGone()) return Value();

                break;
            }
            case 0x53: {  // NewMethod
                const Value nameValue = pop();
                const Value objectValue = pop();
                const u32 argCount = u32(std::max(0, runtime_.toInt32(pop())));
                const std::vector<Value> args = popArgs(argCount);

                if (objectValue.isNullish()) {
                    push(Value());
                    break;
                }

                Object* object = runtime_.toObject(objectValue);
                const std::string name = nameValue.isUndefined() ? std::string() : runtime_.toString(nameValue);
                Value constructorValue = name.empty() ? Value(object) : object->get(runtime_, name);
                Function* constructorFunction =
                    constructorValue.object() ? constructorValue.object()->asFunction() : nullptr;

                if (runtime_.traceLevel() >= 2)
                    Gear::trace(Gear::Channel::FireScript, "fire as: new .%s\n", name.c_str());

                push(constructorFunction ? constructorFunction->construct(runtime_, args) : Value());
                if (baseClipGone()) return Value();
                break;
            }
            case 0x9B:  // DefineFunction
            case 0x8E: {  // DefineFunction2
                // the body follows the record: its size is the record's last u16
                if (payload.size() < kBodySizeFieldBytes) break;

                const u16 bodySize = u16(payload[payload.size() - kBodySizeFieldBytes] |
                                         payload[payload.size() - kBodySizeFieldBytes + 1] << kBitsPerByte);
                const std::span<const u8> body =
                    code.subspan(programCounter, std::min<size_t>(bodySize, code.size() - programCounter));

                programCounter += body.size();

                const Value functionValue = defineFunction(payload.first(payload.size() - kBodySizeFieldBytes), body,
                                                           opcode == 0x8E);  // 0x8E: DefineFunction2
                if (!functionValue.isUndefined()) push(functionValue);

                break;
            }

            // ---- clips
            case 0x22: {  // GetProperty
                const f64 propertyIndex = runtime_.toNumber(pop());
                const Value path = pop();
                DisplayObject* display = targetDisplay() ? targetDisplayObject(targetDisplay(), path, true)
                                                         : targetDisplayObject(baseDisplay(), path, false);
                const char* propertyName = std::isfinite(propertyIndex) && propertyIndex > -1
                                               ? displayPropertyName(u32(propertyIndex))
                                               : nullptr;
                Value property;

                if (display && propertyName) getDisplayProperty(runtime_, *display, propertyName, property);
                push(property);
                break;
            }
            case 0x23: {  // SetProperty
                const Value value = pop();
                const f64 propertyIndex = runtime_.toNumber(pop());
                const Value path = pop();
                DisplayObject* display = targetDisplay() ? targetDisplayObject(targetDisplay(), path, true)
                                                         : targetDisplayObject(baseDisplay(), path, false);
                const char* propertyName = std::isfinite(propertyIndex) && propertyIndex > -1
                                               ? displayPropertyName(u32(propertyIndex))
                                               : nullptr;

                if (display && propertyName) setDisplayProperty(runtime_, *display, propertyName, value);
                break;
            }
            case 0x24: {  // CloneSprite
                const i32 depth = runtime_.toInt32(pop());
                const std::string name = runtime_.toString(pop());
                const Value source = pop();

                if (DisplayObject* display = targetDisplayObject(targetOrRoot(), source, true))
                    duplicateClip(runtime_, *display, name, depth);
                break;
            }
            case 0x25: {  // RemoveSprite
                const Value target = pop();

                if (DisplayObject* display = targetDisplayObject(targetOrRoot(), target, true)) {
                    removeClip(runtime_, *display);
                    if (targetClip_ && !targetClip_->display()) setTargetClip(baseClip_);
                }

                break;
            }
            case 0x27: {  // StartDrag: no pointer in the HUD
                pop();
                const bool lock = runtime_.toBoolean(pop());
                (void)lock;

                if (runtime_.toBoolean(pop())) {
                    for (int i = 0; i < kStartDragConstraintValues; i++) pop();
                }

                break;
            }
            case 0x28:  // EndDrag
                break;

            // ---- the rest
            case 0x30: {  // RandomNumber
                const i32 upperBound = i32(runtime_.toNumber(pop()));

                push(Value(upperBound > 0 ? i32(runtime_.random() % u32(upperBound)) : 0));
                break;
            }
            case 0x34:  // GetTime: the wall clock in ms since the movie loaded (0xB21639)
                push(Value(f64(runtime_.host().timer())));
                break;
            case 0x2D: {  // FSCommand2 (0xB1EC10): the count, the command, the arguments
                const i32 count = runtime_.toInt32(pop());
                if (count < 1) break;

                const std::string command = runtime_.toString(pop());
                std::vector<Value> args;
                for (i32 i = 1; i < count; i++) args.push_back(pop());

                if (runtime_.traceLevel() >= 2)
                    Gear::trace(Gear::Channel::FireScript, "fire as: fscommand2 %s (%d args)\n", command.c_str(),
                                count - 1);

                push(runtime_.host().fscommand2(runtime_, command, args));

                break;
            }
            case 0x2A: {  // Throw: no try in the movies
                const Value thrown = pop();

                runtime_.error("Throw: %s", describe(runtime_, thrown).c_str());
                return Value();
            }
            case 0x8F:  // Try
            case 0x94:  // With
                runtime_.error("action %s isn't implemented", actionName(opcode));
                return Value();
            default:
                runtime_.error("unknown action %#x", opcode);
                break;
        }
    }

    return Value();
}

}  // namespace LyN::FIRe::ActionScript
