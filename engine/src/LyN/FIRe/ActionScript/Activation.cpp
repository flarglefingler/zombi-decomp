#include "FIRe/ActionScript/Activation.h"

#include <cmath>
#include <cstring>

#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/Coverage.h"
#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/Arithmetic.h"
#include "FIRe/ActionScript/ArrayObject.h"
#include "FIRe/ActionScript/Builtins/movie_clip_methods.h"
#include "FIRe/ActionScript/Conversions.h"
#include "FIRe/ActionScript/Operators.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/Scope.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/ActionScript/SuperObject.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "Gear/Logging/Trace.h"

namespace LyN::FIRe::ActionScript {

namespace {

// Flash's recursion limit (256 nested calls) [I: FIRe's isn't traced]
constexpr u32 kMaxCallDepth = 256;

struct Reader {
    std::span<const u8> d;
    size_t p = 0;
    bool ok = true;

    u8 u8_() {
        if (p + 1 > d.size()) return ok = false, 0;
        return d[p++];
    }

    u16 u16_() {
        if (p + 2 > d.size()) return ok = false, 0;
        const u16 v = u16(d[p] | d[p + 1] << 8);
        p += 2;
        return v;
    }

    u32 u32_() {
        if (p + 4 > d.size()) return ok = false, 0;
        const u32 v = u32(d[p]) | u32(d[p + 1]) << 8 | u32(d[p + 2]) << 16 | u32(d[p + 3]) << 24;
        p += 4;
        return v;
    }

    std::string cstr() {
        size_t e = p;
        while (e < d.size() && d[e]) e++;
        if (e >= d.size()) {
            ok = false;
            p = d.size();
            return {};
        }

        std::string s(reinterpret_cast<const char*>(d.data() + p), e - p);
        p = e + 1;
        return s;
    }
};

std::string describe(Runtime& rt, const Value& v) {
    switch (v.type()) {
        case Value::Type::Undefined:
            return "undefined";
        case Value::Type::Null:
            return "null";
        case Value::Type::Boolean:
            return v.boolean() ? "true" : "false";
        case Value::Type::Number:
            return numberToString(v.number());
        case Value::Type::String:
            return "\"" + v.string() + "\"";
        case Value::Type::Object: {
            Object* o = v.object();
            if (o->cls() == Object::Class::Stage) {
                DisplayObject* d = static_cast<StageObject*>(o)->display();
                return d ? "[" + displayPath(*d) + "]" : "[removed clip]";
            }

            return o->isFunction() ? "[function]" : "[object]";
        }
    }

    return "?";
}

}  // namespace

Activation::Activation(Runtime& rt, Scope* scope, Value thisVal, StageObject* baseClip, u8 swfVersion,
                       std::shared_ptr<const ConstantPool> pool, Value* registers, u32 registerCount)
    : rt_(rt), scope_(scope), this_(std::move(thisVal)), baseClip_(baseClip), targetClip_(baseClip),
      swfVersion_(swfVersion), pool_(std::move(pool)), registers_(registers), registerCount_(registerCount) {}

void Activation::runClipCode(Runtime& rt, StageObject* clip, std::span<const u8> code, const char* what) {
    if (!clip || !clip->display()) return;
    Scope* global = rt.heap().make<Scope>(nullptr, Scope::Kind::Global, rt.global());
    Scope* scope = rt.heap().make<Scope>(global, Scope::Kind::Target, clip);
    if (rt.traceLevel() >= 2)
        Gear::trace(Gear::Channel::FireScript, "fire as: %s on %s\n", what, displayPath(*clip->display()).c_str());
    Activation a(rt, scope, Value(clip), clip, rt.swfVersion(), rt.constantPool, rt.globalRegisters, 4);
    const Value* callerThis = rt.currentThis;
    rt.currentThis = &a.this_;
    rt.callDepth++;
    a.run(code);
    rt.callDepth--;
    rt.currentThis = callerThis;
}

// Ruffle's Avm1Function::exec (core/src/avm1/function.rs, MIT): a closure (SWF 6+) over the scope
// it was defined in, with a new local scope; registers preloaded in order from 1 (this,
// arguments, super, _root, _parent, _global) by DefineFunction2's flags; the arguments in their
// registers or as locals
Value Activation::runFunction(Runtime& rt, ScriptFunction& fn, const Value& thisVal, Args args, u8 depth) {
    if (rt.callDepth >= kMaxCallDepth) {
        rt.error("call depth past %u", kMaxCallDepth);
        return Value();
    }

    const FunctionCode& code = fn.code();
    StageObject* base = fn.baseClip();
    if (!base || !base->display()) {
        Object* t = thisVal.object();
        base = t && t->cls() == Object::Class::Stage && static_cast<StageObject*>(t)->display()
                   ? static_cast<StageObject*>(t)
                   : rt.objectFor(rt.host().root());
    }

    Object* locals = rt.heap().make<Object>();
    Scope* scope = rt.heap().make<Scope>(fn.scope(), Scope::Kind::Local, locals);
    std::vector<Value> registers(code.registerCount);

    // A function that preloads or suppresses `this` reads its caller's by name (Ruffle's
    // is_this_inherited, MIT; [I] with no script running, _global, as Ruffle's from_nothing)
    const u16 f = code.flags;
    const bool inherited = f & (FunctionCode::kPreloadThis | FunctionCode::kSuppressThis);
    const Value localThis = !inherited ? thisVal : rt.currentThis ? *rt.currentThis : Value(rt.global());
    Activation a(rt, scope, localThis, base, fn.swfVersion(), fn.pool(),
                 code.v2 ? registers.data() : rt.globalRegisters, code.v2 ? code.registerCount : 4);
    u8 r = 1;

    auto preload = [&](const Value& v) {
        if (r < registers.size()) registers[r] = v;
        r++;
    };

    if (f & FunctionCode::kPreloadThis) preload(f & FunctionCode::kSuppressThis ? Value() : thisVal);
    if (!(f & FunctionCode::kSuppressArguments) || (f & FunctionCode::kPreloadArguments)) {
        ArrayObject* arguments = rt.makeArray(args);
        arguments->define("callee", Value(static_cast<Object*>(&fn)), kDontEnum);
        arguments->define("caller", rt.currentCallee ? Value(static_cast<Object*>(rt.currentCallee)) : Value::null(),
                          kDontEnum);
        if (f & FunctionCode::kPreloadArguments)
            preload(Value(static_cast<Object*>(arguments)));
        else
            locals->define("arguments", Value(static_cast<Object*>(arguments)));
    }

    if ((f & FunctionCode::kPreloadSuper) || !(f & FunctionCode::kSuppressSuper)) {
        Object* thisObj = thisVal.object();
        Object* zuper =
            thisObj && !(f & FunctionCode::kSuppressSuper) ? rt.heap().make<SuperObject>(rt, thisObj, depth) : nullptr;

        if (f & FunctionCode::kPreloadSuper)
            preload(zuper ? Value(zuper) : Value());
        else if (zuper)
            locals->define("super", Value(zuper));
    }

    if (f & FunctionCode::kPreloadRoot) preload(objectOf(rt, rootOf(base->display())));
    if (f & FunctionCode::kPreloadParent) {
        // a root has no _parent: nothing is preloaded, and _global takes its register (Flash's)
        if (DisplayObject* parent = base->display()->parent()) preload(objectOf(rt, parent));
    }

    if (f & FunctionCode::kPreloadGlobal) preload(Value(rt.global()));
    for (size_t i = 0; i < code.params.size(); i++) {
        const FunctionCode::Param& p = code.params[i];
        const Value& v = arg(args, i);
        if (p.reg) {
            if (code.v2 && p.reg < registers.size()) registers[p.reg] = v;
        } else {
            locals->define(p.name, v);
        }
    }

    if (rt.traceLevel() >= 2)
        Gear::trace(Gear::Channel::FireScript, "fire as: call %s(%zu args)\n",
                    code.name.empty() ? "<anonymous>" : code.name.c_str(), args.size());
    ScriptFunction* callerCallee = rt.currentCallee;
    const Value* callerThis = rt.currentThis;
    rt.currentCallee = &fn;
    rt.currentThis = &a.this_;
    rt.callDepth++;
    const Value result = a.run(code.code);
    rt.callDepth--;
    rt.currentCallee = callerCallee;
    rt.currentThis = callerThis;

    return result;
}

Value Activation::pop() {
    if (stack_.empty()) return Value();
    Value v = std::move(stack_.back());
    stack_.pop_back();
    return v;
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

void Activation::setReg(u8 index, Value v) {
    if (index < registerCount_) registers_[index] = std::move(v);
}

DisplayObject* Activation::baseDisplay() const { return baseClip_ ? baseClip_->display() : nullptr; }

DisplayObject* Activation::targetDisplay() const { return targetClip_ ? targetClip_->display() : nullptr; }

DisplayObject* Activation::targetOrRoot() const {
    if (DisplayObject* t = targetDisplay()) return t;
    if (DisplayObject* b = baseDisplay()) return rootOf(b);
    return &rt_.host().root();
}

MovieClip* Activation::targetMovieClip() const {
    DisplayObject* t = targetDisplay();
    return t && t->kind() == DisplayObject::Kind::MovieClip ? static_cast<MovieClip*>(t) : nullptr;
}

Object* Activation::rootObject() const { return objectOf(rt_, rootOf(targetOrRoot())).object(); }

bool Activation::baseClipGone() const { return baseClip_ && !baseClip_->display(); }

bool Activation::inLocalScope() const {
    for (Scope* s = scope_; s; s = s->parent()) {
        if (s->kind() == Scope::Kind::Local) return true;
        if (s->kind() == Scope::Kind::Target) return false;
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
        Value val;
        if (path.compare(0, 2, "..") == 0 && (path.size() == 2 || path[2] == '/' || path[2] == ':' || path[2] == '.')) {
            if (path.size() > 2 && path[2] == '/') slash = true;
            path = path.size() > 3 ? path.substr(3) : "";
            DisplayObject* d =
                object->cls() == Object::Class::Stage ? static_cast<StageObject*>(object)->display() : nullptr;
            if (!d || !d->parent()) return nullptr;
            val = objectOf(rt_, d->parent());
        } else {
            size_t pos = 0;
            while (pos < path.size()) {
                const char c = path[pos];
                if (c == ':' || (c == '.' && !slash)) break;
                if (c == '/') {
                    slash = true;
                    break;
                }

                pos++;
            }

            const std::string name = path.substr(0, pos);
            path = pos + 1 <= path.size() ? path.substr(pos + 1) : "";
            if (handleThis && name == "this") {
                val = this_;
            } else if (firstElement && name == "_root") {
                val = Value(rootObject());
            } else if (firstElement && (name == "_level0" || name == "_flash0")) {
                val = Value(rootObject());
            } else {
                DisplayObject* d =
                    object->cls() == Object::Class::Stage ? static_cast<StageObject*>(object)->display() : nullptr;
                if (DisplayObject* child = d ? childNamed(d, name) : nullptr)
                    val = objectOf(rt_, child);
                else
                    val = object->get(rt_, name);
            }
        }

        firstElement = false;
        object = val.object();
        if (!object) return nullptr;
    }

    return object;
}

DisplayObject* Activation::targetDisplayObject(DisplayObject* start, const Value& target, bool allowEmpty) {
    if (Object* o = target.object())
        if (o->cls() == Object::Class::Stage) return static_cast<StageObject*>(o)->display();
    const std::string path = rt_.toString(target);
    if (!allowEmpty && path.empty()) return nullptr;
    Object* from = objectOf(rt_, start).object();
    Object* o = from ? resolveTargetPath(from, path, true, false) : nullptr;

    return o && o->cls() == Object::Class::Stage ? static_cast<StageObject*>(o)->display() : nullptr;
}

Value Activation::resolve(const std::string& name, Object** holder) {
    if (holder) *holder = nullptr;
    if (name == "this") return this_;
    Object* removedFallback = objectOf(rt_, targetOrRoot()).object();
    return scope_->resolve(rt_, name, holder, removedFallback);
}

// Ruffle's get_variable (MIT): "path.var" / "path:var" resolved from each scope's object; a slash
// path to a clip; else a name through the scope chain
Value Activation::getVariable(const std::string& path, Object** holder) {
    if (holder) *holder = nullptr;
    const size_t sep = path.find_last_of(":.");
    if (sep != std::string::npos) {
        const std::string objPath = path.substr(0, sep), var = path.substr(sep + 1);
        if (objPath.empty()) return Value();
        for (Scope* s = scope_; s; s = s->parent())
            if (Object* o = resolveTargetPath(s->object(), objPath, true, true))
                if (o->has(rt_, var)) {
                    if (holder) *holder = o;
                    return o->get(rt_, var);
                }

        return Value();
    }

    if (path.find('/') != std::string::npos) {
        for (Scope* s = scope_; s; s = s->parent())
            if (Object* o = resolveTargetPath(s->object(), path, false, false)) return Value(o);
    }

    return resolve(path, holder);
}

void Activation::setVariable(const std::string& path, const Value& value) {
    if (path.empty()) return;
    if (path == "this") {
        this_ = value;
        return;
    }

    const size_t sep = path.find_last_of(":.");
    if (sep != std::string::npos) {
        const std::string objPath = path.substr(0, sep), var = path.substr(sep + 1);
        for (Scope* s = scope_; s; s = s->parent())
            if (Object* o = resolveTargetPath(s->object(), objPath, true, true)) {
                o->set(rt_, var, value);
                return;
            }

        return;
    }

    scope_->set(rt_, path, value, objectOf(rt_, targetOrRoot()).object());
}

void Activation::defineLocal(const std::string& name, const Value& value) {
    if (!inLocalScope() && name.find_first_of(":.") != std::string::npos)
        setVariable(name, value);
    else
        scope_->defineLocal(rt_, name, value);
}

void Activation::setTargetClip(StageObject* clip) {
    targetClip_ = clip && clip->display() ? clip : nullptr;
    Object* scopeObject = objectOf(rt_, targetOrRoot()).object();
    scope_ = Scope::withTarget(rt_, scope_, scopeObject);
}

void Activation::setTarget(const std::string& target) {
    DisplayObject* base = baseDisplay();
    StageObject* clip = nullptr;
    if (target.empty()) {
        clip = baseClip_;
    } else if (base) {
        Object* o = resolveTargetPath(objectOf(rt_, base).object(), target, true, false);
        if (o && o->cls() == Object::Class::Stage) clip = static_cast<StageObject*>(o);
    }

    setTargetClip(clip);
}

Value Activation::callValue(const Value& fn, const Value& thisVal, Args args, u8 depth, const std::string& name) {
    // `super(args)` called by name (CallFunction "super"): the constructor above (Ruffle's
    // SuperObject::call)
    if (fn.object() && fn.object()->cls() == Object::Class::Super)
        return static_cast<SuperObject*>(fn.object())->construct(rt_, args);
    Function* f = fn.object() ? fn.object()->asFunction() : nullptr;
    if (!f) {
        if (rt_.traceLevel() >= 2)
            Gear::trace(Gear::Channel::FireScript, "fire as: %s is not a function\n", name.c_str());
        return Value();
    }

    if (rt_.traceLevel() >= 2 && f->cls() == Object::Class::Function && !dynamic_cast<ScriptFunction*>(f))
        Gear::trace(Gear::Channel::FireScript, "fire as: native %s(%zu args)\n", name.c_str(), args.size());
    return f->call(rt_, thisVal, args, depth);
}

Value Activation::callMethodOn(const Value& objectVal, const std::string& name, Args args) {
    if (objectVal.isNullish()) return Value();
    Object* object = rt_.toObject(objectVal);
    if (!object) return Value();
    if (object->cls() == Object::Class::Super) {
        SuperObject* zuper = static_cast<SuperObject*>(object);
        return name.empty() ? zuper->construct(rt_, args) : zuper->callMethod(rt_, name, args);
    }

    if (name.empty()) return callValue(Value(object), Value(), args, 0, "<anonymous>");
    Value fn;
    u8 depth = 0;
    const Value thisVal(object);

    if (!object->find(rt_, name, thisVal, fn, depth, true)) {
        if (rt_.traceLevel() >= 2)
            Gear::trace(Gear::Channel::FireScript, "fire as: no method %s on %s\n", name.c_str(),
                        describe(rt_, objectVal).c_str());
        return Value();
    }

    return callValue(fn, thisVal, args, std::max<u8>(depth, 1), name);
}

// DefineFunction (v1) / DefineFunction2: a function object whose `prototype` is a new object
// with `constructor` (Ruffle's action_define_function); named, it's defined as a local, else pushed
Value Activation::defineFunction(std::span<const u8> payload, std::span<const u8> body, bool v2) {
    Reader r{payload};
    auto code = std::make_shared<FunctionCode>();
    code->name = r.cstr();
    const u16 count = r.u16_();
    code->v2 = v2;
    if (v2) {
        code->registerCount = r.u8_();
        code->flags = r.u16_();
        for (u16 i = 0; i < count; i++) {
            FunctionCode::Param p;
            p.reg = r.u8_();
            p.name = r.cstr();
            code->params.push_back(std::move(p));
        }
    } else {
        for (u16 i = 0; i < count; i++) code->params.push_back({0, r.cstr()});
    }

    code->code = body;
    StageObject* base = baseClip_;
    auto* fn =
        rt_.heap().make<ScriptFunction>(Value(rt_.classes().functionProto), code, scope_, pool_, base, swfVersion_);
    Object* prototype = rt_.makeObject();

    prototype->define("constructor", Value(static_cast<Object*>(fn)), kDontEnum);
    fn->define("prototype", Value(prototype), kDontEnum | kDontDelete);
    const Value v(static_cast<Object*>(fn));
    if (!code->name.empty()) {
        defineLocal(code->name, v);
        return Value();
    }

    return v;
}

Value Activation::run(std::span<const u8> code) {
    size_t pc = 0;
    while (pc < code.size()) {
        const size_t start = pc;
        const u8 op = code[pc++];
        coverage().actions[op]++;
        std::span<const u8> payload;
        if (op >= 0x80) {
            if (pc + 2 > code.size()) break;
            const u16 len = u16(code[pc] | code[pc + 1] << 8);
            pc += 2;
            if (pc + len > code.size()) {
                rt_.error("action %#x at %zu runs past its block", op, start);
                break;
            }

            payload = code.subspan(pc, len);
            pc += len;
        }

        if (rt_.traceLevel() >= 1) {
            std::string top = stack_.empty() ? "" : describe(rt_, stack_.back());
            Gear::trace(Gear::Channel::FireScript, "fire as: %05zx %s%s%s\n", start, actionName(op),
                        stack_.empty() ? "" : "  top=", top.c_str());
        }

        switch (op) {
            case 0x00:  // End
                return Value();

            // ---- SWF 3 timeline actions (on the target clip)
            case 0x04:  // NextFrame
                if (MovieClip* c = targetMovieClip()) nextFrame(rt_, *c);
                break;
            case 0x05:  // PreviousFrame
                if (MovieClip* c = targetMovieClip()) prevFrame(rt_, *c);
                break;
            case 0x06:  // Play
                if (MovieClip* c = targetMovieClip()) c->play();
                break;
            case 0x07:  // Stop
                if (MovieClip* c = targetMovieClip()) c->stop();
                break;
            case 0x08:  // ToggleQuality: the quality isn't the scripts' to change in FIRe [I]
            case 0x09:  // StopSounds: no sounds in the movies
                break;
            case 0x81: {  // GotoFrame: u16 frame (0-based), stopping
                Reader r{payload};
                const u16 frame = r.u16_();
                if (MovieClip* c = targetMovieClip()) {
                    c->stop();
                    gotoFrameNumber(rt_, *c, i32(frame) + 1);
                }

                break;
            }
            case 0x8C: {  // GoToLabel: stop and goto, if the label is there (0xB201F0's 0x8C)
                Reader r{payload};
                const std::string label = r.cstr();
                if (MovieClip* c = targetMovieClip()) {
                    if (c->labelFrame(label)) c->stop();
                    gotoLabel(rt_, *c, label);
                }

                break;
            }
            case 0x9F: {  // GotoFrame2: flags (bit 0 play, bit 1 scene bias), u16 bias; the frame popped
                Reader r{payload};
                const u8 flags = r.u8_();
                const u16 bias = (flags & 2) ? r.u16_() : 0;
                const Value frame = pop();

                if (MovieClip* c = targetMovieClip()) gotoFrameValue(rt_, *c, frame, flags & 1, bias);
                break;
            }
            case 0x8A: {  // WaitForFrame: every frame is loaded
                break;
            }
            case 0x8D:  // WaitForFrame2
                pop();
                break;
            case 0x8B: {  // SetTarget
                Reader r{payload};
                setTarget(r.cstr());
                break;
            }
            case 0x20: {  // SetTarget2
                const Value t = pop();
                if (baseClipGone()) {
                    targetClip_ = nullptr;
                } else if (t.isUndefined()) {
                    setTargetClip(nullptr);  // SWF 7+: no target
                } else {
                    setTarget(rt_.toString(t));
                }

                break;
            }
            case 0x83:    // GetURL
            case 0x9A: {  // GetURL2 (pops the target and the URL)
                if (op == 0x9A) {
                    pop();
                    pop();
                }

                rt_.error("GetURL: loading isn't supported");
                break;
            }

            // ---- stack and arithmetic
            case 0x96: {  // Push
                Reader r{payload};
                while (r.p < payload.size() && r.ok) {
                    const u8 type = r.u8_();
                    switch (type) {
                        case 0:
                            push(Value(r.cstr()));
                            break;
                        case 1: {
                            const u32 bits = r.u32_();
                            f32 f;
                            std::memcpy(&f, &bits, 4);
                            push(Value(f64(f)));

                            break;
                        }
                        case 2:
                            push(Value::null());
                            break;
                        case 3:
                            push(Value());
                            break;
                        case 4:
                            push(reg(r.u8_()));
                            break;
                        case 5:
                            push(Value(r.u8_() != 0));
                            break;
                        case 6: {  // the two 32-bit halves swapped
                            const u64 hi = r.u32_(), lo = r.u32_();
                            const u64 bits = hi << 32 | lo;
                            f64 d;

                            std::memcpy(&d, &bits, 8);
                            push(Value(d));
                            break;
                        }
                        case 7:
                            push(Value(f64(i32(r.u32_()))));
                            break;
                        case 8:
                        case 9: {
                            const u16 i = type == 8 ? r.u8_() : r.u16_();
                            if (pool_ && i < pool_->size())
                                push(Value((*pool_)[i]));
                            else
                                push(Value());

                            break;
                        }
                        default:
                            rt_.error("Push: value type %u", type);
                            r.p = payload.size();
                            break;
                    }
                }

                break;
            }
            case 0x17:  // Pop
                pop();
                break;
            case 0x26: {  // Trace: FIRe pops the value and prints nothing (0xB201F0: case 0x26 is 0x17)
                const Value v = pop();
                if (rt_.flashTrace)
                    rt_.traceOutput(v.isUndefined() ? "undefined" : rt_.toString(v));  // (Flash: always "undefined")
                else if (rt_.traceLevel() >= 1)
                    rt_.traceOutput(v.isString() ? v.string() : describe(rt_, v));

                break;
            }
            case 0x4C: {  // PushDuplicate
                const Value v = pop();
                push(v);
                push(v);
                break;
            }
            case 0x4D: {  // StackSwap
                const Value a = pop(), b = pop();
                push(a);
                push(b);
                break;
            }
            case 0x87: {  // StoreRegister: the value stays on the stack
                Reader r{payload};
                const u8 index = r.u8_();
                setReg(index, stack_.empty() ? Value() : stack_.back());
                break;
            }
            case 0x88: {  // ConstantPool: this code's and the runtime's (the next blocks start with it)
                Reader r{payload};
                const u16 n = r.u16_();
                auto pool = std::make_shared<ConstantPool>();

                pool->reserve(n);
                for (u16 i = 0; i < n && r.ok; i++) pool->push_back(r.cstr());
                pool_ = pool;
                rt_.constantPool = pool;

                break;
            }
            case 0x0A: {  // Add (SWF 4)
                const f64 a = rt_.toNumber(pop()), b = rt_.toNumber(pop());
                push(Value(arith::add(b, a)));
                break;
            }
            case 0x0B: {  // Subtract
                const f64 a = rt_.toNumber(pop()), b = rt_.toNumber(pop());
                push(Value(arith::subtract(b, a)));
                break;
            }
            case 0x0C: {  // Multiply
                const Value a = pop(), b = pop();
                push(Value(arith::multiply(rt_.toNumber(b), rt_.toNumber(a))));
                break;
            }
            case 0x0D: {  // Divide (SWF 5+: NaN or an infinity by zero)
                const f64 a = rt_.toNumber(pop()), b = rt_.toNumber(pop());
                push(Value(arith::divide(b, a)));
                break;
            }
            case 0x3F: {  // Modulo
                const f64 a = rt_.toNumber(pop()), b = rt_.toNumber(pop());
                push(Value(arith::modulo(b, a)));
                break;
            }
            case 0x47: {  // Add2
                const Value a = pop(), b = pop();
                push(add2(rt_, b, a));
                break;
            }
            case 0x50:  // Increment
                push(Value(arith::add(rt_.toNumber(pop()), 1.0)));

                break;
            case 0x51:  // Decrement
                push(Value(arith::subtract(rt_.toNumber(pop()), 1.0)));
                break;
            case 0x4A:  // ToNumber
                push(Value(rt_.toNumber(pop())));

                break;
            case 0x4B:  // ToString
                push(Value(rt_.toString(pop())));
                break;
            case 0x18:  // ToInteger
                push(Value(rt_.toInt32(pop())));

                break;
            case 0x60: {  // BitAnd
                const i32 a = rt_.toInt32(pop()), b = rt_.toInt32(pop());
                push(Value(a & b));
                break;
            }
            case 0x61: {  // BitOr
                const i32 a = rt_.toInt32(pop()), b = rt_.toInt32(pop());
                push(Value(a | b));
                break;
            }
            case 0x62: {  // BitXor
                const i32 a = rt_.toInt32(pop()), b = rt_.toInt32(pop());
                push(Value(b ^ a));
                break;
            }
            case 0x63: {  // BitLShift
                const i32 a = rt_.toInt32(pop()) & 31, b = rt_.toInt32(pop());
                push(Value(i32(u32(b) << a)));
                break;
            }
            case 0x64: {  // BitRShift
                const u32 a = u32(rt_.toInt32(pop())) & 31;
                const i32 b = rt_.toInt32(pop());
                push(Value(b >> a));
                break;
            }
            case 0x65: {  // BitURShift: SWF 8's result is signed (Flash's)
                const u32 a = u32(rt_.toInt32(pop())) & 31;
                const u32 b = u32(rt_.toInt32(pop()));
                const u32 r = b >> a;

                push(swfVersion_ >= 8 && swfVersion_ <= 9 ? Value(i32(r)) : Value(r));
                break;
            }

            // ---- comparisons and logic
            case 0x0E: {  // Equals (SWF 4, numeric)
                const f64 a = rt_.toNumber(pop()), b = rt_.toNumber(pop());
                push(Value(b == a));
                break;
            }
            case 0x0F: {  // Less (SWF 4, numeric)
                const f64 a = rt_.toNumber(pop()), b = rt_.toNumber(pop());
                push(Value(b < a));
                break;
            }
            case 0x10: {  // And
                const bool a = rt_.toBoolean(pop()), b = rt_.toBoolean(pop());
                push(Value(b && a));
                break;
            }
            case 0x11: {  // Or
                const bool a = rt_.toBoolean(pop()), b = rt_.toBoolean(pop());
                push(Value(b || a));
                break;
            }
            case 0x12:  // Not
                push(Value(!rt_.toBoolean(pop())));

                break;
            case 0x49: {  // Equals2
                const Value a = pop(), b = pop();
                push(Value(abstractEquals(rt_, b, a)));
                break;
            }
            case 0x66: {  // StrictEquals
                const Value a = pop(), b = pop();
                push(Value(strictEquals(a, b)));
                break;
            }
            case 0x48: {  // Less2
                const Value a = pop(), b = pop();
                push(abstractLess(rt_, b, a));
                break;
            }
            case 0x67: {  // Greater
                const Value a = pop(), b = pop();
                push(abstractLess(rt_, a, b));
                break;
            }

            // ---- SWF 4 strings (UTF-16 code units in SWF 6+)
            case 0x13: {  // StringEquals
                const std::string a = rt_.toString(pop()), b = rt_.toString(pop());
                push(Value(b == a));
                break;
            }
            case 0x29: {  // StringLess
                const std::string a = rt_.toString(pop()), b = rt_.toString(pop());
                push(Value(toUtf16(b) < toUtf16(a)));
                break;
            }
            case 0x68: {  // StringGreater
                const std::string a = rt_.toString(pop()), b = rt_.toString(pop());
                push(Value(toUtf16(b) > toUtf16(a)));
                break;
            }
            case 0x21: {  // StringAdd
                const std::string a = rt_.toString(pop()), b = rt_.toString(pop());

                push(Value(b + a));
                break;
            }
            case 0x14:    // StringLength
            case 0x31: {  // MBStringLength
                push(Value(f64(toUtf16(rt_.toString(pop())).size())));
                break;
            }
            case 0x15:    // StringExtract
            case 0x35: {  // MBStringExtract
                const i32 len = rt_.toInt32(pop());
                const i32 startIndex = rt_.toInt32(pop());
                const std::u16string s = toUtf16(rt_.toString(pop()));
                const size_t from = startIndex >= 1 ? size_t(startIndex - 1) : 0;
                size_t end = s.size();

                if (len >= 0 && from + size_t(len) <= s.size()) end = from + size_t(len);
                push(Value(toUtf8(s.substr(std::min(from, end), end - std::min(from, end)))));
                break;
            }
            case 0x32:    // CharToAscii
            case 0x36: {  // MBCharToAscii
                const std::u16string s = toUtf16(rt_.toString(pop()));
                push(Value(f64(s.empty() ? 0 : s[0])));
                break;
            }
            case 0x33:    // AsciiToChar
            case 0x37: {  // MBAsciiToChar
                const u16 c = u16(rt_.toInt32(pop()));
                push(Value(c ? toUtf8(char16_t(c)) : std::string()));
                break;
            }

            // ---- control flow
            case 0x99: {  // Jump
                Reader r{payload};
                const i16 off = i16(r.u16_());
                pc = size_t(i64(pc) + off);
                break;
            }
            case 0x9D: {  // If
                Reader r{payload};
                const i16 off = i16(r.u16_());
                if (rt_.toBoolean(pop())) pc = size_t(i64(pc) + off);
                break;
            }
            case 0x9E: {  // Call: a frame's actions
                pop();
                rt_.error("Call (a frame's actions) isn't supported");
                break;
            }
            case 0x3E:  // Return
                return pop();

            // ---- variables
            case 0x1C: {  // GetVariable
                const std::string name = rt_.toString(pop());
                push(getVariable(name));
                break;
            }
            case 0x1D: {  // SetVariable
                const Value value = pop();
                const std::string name = rt_.toString(pop());
                setVariable(name, value);
                break;
            }
            case 0x3C: {  // DefineLocal
                const Value value = pop();
                const std::string name = rt_.toString(pop());
                defineLocal(name, value);
                break;
            }
            case 0x41: {  // DefineLocal2: undefined unless it exists
                const std::string name = rt_.toString(pop());
                if (!inLocalScope() && name.find_first_of(":.") != std::string::npos) {
                    if (getVariable(name).isUndefined()) setVariable(name, Value());
                } else if (!scope_->object()->has(rt_, name)) {
                    scope_->defineLocal(rt_, name, Value());
                }

                break;
            }
            case 0x3A: {  // Delete
                const std::string name = rt_.toString(pop());
                const Value object = pop();
                Object* o = object.object();

                push(Value(o ? o->remove(rt_, name) : false));
                break;
            }
            case 0x3B: {  // Delete2
                const std::string name = rt_.toString(pop());
                bool done = false;
                const size_t sep = name.find_last_of(":.");

                if (sep != std::string::npos) {
                    if (Object* o = getVariable(name.substr(0, sep)).object())
                        done = o->remove(rt_, name.substr(sep + 1));
                } else {
                    done = scope_->remove(rt_, name);
                }

                push(Value(done));
                break;
            }

            // ---- objects
            case 0x4E: {  // GetMember
                const std::string name = rt_.toString(pop());
                const Value objectVal = pop();
                Object* o = rt_.toObject(objectVal);

                push(o ? o->get(rt_, name) : Value());
                break;
            }
            case 0x4F: {  // SetMember
                const Value value = pop();
                const std::string name = rt_.toString(pop());
                const Value objectVal = pop();

                if (Object* o = objectVal.object()) o->set(rt_, name, value);
                break;
            }
            case 0x43: {  // InitObject: count, then (value, name) pairs from the top
                const f64 n = rt_.toNumber(pop());
                if (n < 0 || n > 2147483647.0) {
                    push(Value());
                    break;
                }

                Object* o = rt_.makeObject();
                for (i32 i = 0; i < i32(n); i++) {
                    const Value value = pop();
                    const std::string name = rt_.toString(pop());
                    o->set(rt_, name, value);
                }

                push(Value(o));
                break;
            }
            case 0x42: {  // InitArray: count, then the elements from the top (element 0 first)
                const f64 n = rt_.toNumber(pop());
                if (n < 0 || n > 2147483647.0) {
                    push(Value());
                    break;
                }

                std::vector<Value> elements;
                for (i32 i = 0; i < i32(n); i++) elements.push_back(pop());
                push(Value(static_cast<Object*>(rt_.makeArray(elements))));
                break;
            }
            case 0x44:  // TypeOf
                push(Value(rt_.typeOf(pop())));
                break;
            case 0x54: {  // InstanceOf
                const Value ctor = pop(), object = pop();
                push(Value(instanceOf(rt_, object, ctor)));
                break;
            }
            case 0x2B: {  // CastOp: the object if it's an instance, else null
                const Value object = pop(), ctor = pop();
                push(instanceOf(rt_, object, ctor) ? object : Value::null());
                break;
            }
            case 0x2C: {  // ImplementsOp: the interfaces' prototypes on the constructor's
                // (instanceof follows them; SWF 7+; a count that's an object is 0, primitives
                // aren't made objects: Ruffle's action_implements_op, MIT)
                Object* ctor = pop().object();
                const Value countVal = pop();
                const i32 count = countVal.isObject() ? 0 : rt_.toInt32(countVal);
                const i32 n = std::min<i32>(std::max(count, 0), i32(stack_.size()));

                if (n <= 0) break;
                std::vector<Object*> interfaces;
                for (i32 i = 0; i < n; i++)
                    if (Object* proto = ownPrototype(rt_, pop().object())) interfaces.push_back(proto);
                if (rt_.swfVersion() >= 7)
                    if (Object* proto = ownPrototype(rt_, ctor)) proto->interfaces() = std::move(interfaces);

                break;
            }
            case 0x69: {  // Extends
                const Value superclass = pop(), subclass = pop();
                Object* sup = superclass.object();
                Object* sub = subclass.object();

                if (!sup || !sub) break;
                Object* proto = rt_.heap().make<Object>(sup->get(rt_, "prototype"));
                proto->define("constructor", superclass, kDontEnum);
                proto->define("__constructor__", superclass, kDontEnum);
                sub->set(rt_, "prototype", Value(proto));

                break;
            }
            case 0x46:    // Enumerate: a variable's name
            case 0x55: {  // Enumerate2: an object
                const Value v = op == 0x46 ? getVariable(rt_.toString(pop())) : pop();
                push(Value());  // the end of the names
                if (Object* o = v.object()) {
                    std::vector<std::string> keys = o->keys(rt_);
                    if (coverage().enabled) {  // what the scripts enumerate (docs/open-traces: OT-0246)
                        static const char* kinds[] = {"an object",
                                                      "a function",
                                                      "an array",
                                                      "a string object",
                                                      "a number object",
                                                      "a boolean object",
                                                      "a clip or text field",
                                                      "a super object",
                                                      "a text format"};

                        noteEvent(o == rt_.global() ? std::string("enumerate: _global")
                                                    : std::string("enumerate: ") + kinds[size_t(o->cls())]);
                    }

                    for (size_t i = keys.size(); i-- > 0;) push(Value(keys[i]));
                }

                break;
            }
            case 0x45: {  // TargetPath
                const Value v = pop();
                Object* o = v.object();
                if (o && o->cls() == Object::Class::Stage && static_cast<StageObject*>(o)->display())
                    push(Value(displayPath(*static_cast<StageObject*>(o)->display())));
                else
                    push(Value());

                break;
            }

            // ---- calls
            case 0x3D: {  // CallFunction
                const std::string name = rt_.toString(pop());
                const u32 n = u32(std::max(0, rt_.toInt32(pop())));
                const std::vector<Value> args = popArgs(n);

                // `this` is the object the function was found on (a scope's), else the target
                // clip (Ruffle's call_with_default_this)
                Object* holder = nullptr;
                const Value fn = getVariable(name, &holder);
                push(callValue(fn, holder ? Value(holder) : objectOf(rt_, targetOrRoot()), args, 0, name));
                if (baseClipGone()) return Value();

                break;
            }
            case 0x52: {  // CallMethod
                const Value nameVal = pop();
                const Value objectVal = pop();
                const u32 n = u32(std::max(0, rt_.toInt32(pop())));
                const std::vector<Value> args = popArgs(n);
                const std::string name = nameVal.isUndefined() ? std::string() : rt_.toString(nameVal);

                push(callMethodOn(objectVal, name, args));
                if (baseClipGone()) return Value();
                break;
            }
            case 0x40: {  // NewObject
                const std::string name = rt_.toString(pop());
                const u32 n = u32(std::max(0, rt_.toInt32(pop())));
                const std::vector<Value> args = popArgs(n);
                const Value ctor = resolve(name);
                Function* f = ctor.object() ? ctor.object()->asFunction() : nullptr;

                if (rt_.traceLevel() >= 2) Gear::trace(Gear::Channel::FireScript, "fire as: new %s\n", name.c_str());
                push(f ? f->construct(rt_, args) : Value());
                if (!f) rt_.error("new %s: not a constructor", name.c_str());
                if (baseClipGone()) return Value();

                break;
            }
            case 0x53: {  // NewMethod
                const Value nameVal = pop();
                const Value objectVal = pop();
                const u32 n = u32(std::max(0, rt_.toInt32(pop())));
                const std::vector<Value> args = popArgs(n);

                if (objectVal.isNullish()) {
                    push(Value());
                    break;
                }

                Object* object = rt_.toObject(objectVal);
                const std::string name = nameVal.isUndefined() ? std::string() : rt_.toString(nameVal);
                Value ctor = name.empty() ? Value(object) : object->get(rt_, name);
                Function* f = ctor.object() ? ctor.object()->asFunction() : nullptr;

                if (rt_.traceLevel() >= 2) Gear::trace(Gear::Channel::FireScript, "fire as: new .%s\n", name.c_str());
                push(f ? f->construct(rt_, args) : Value());
                if (baseClipGone()) return Value();
                break;
            }
            case 0x9B:    // DefineFunction
            case 0x8E: {  // DefineFunction2
                // the body follows the record: its size is the record's last u16
                if (payload.size() < 2) break;
                const u16 bodySize = u16(payload[payload.size() - 2] | payload[payload.size() - 1] << 8);
                const std::span<const u8> body = code.subspan(pc, std::min<size_t>(bodySize, code.size() - pc));
                pc += body.size();
                const Value fn = defineFunction(payload.first(payload.size() - 2), body, op == 0x8E);
                if (!fn.isUndefined()) push(fn);

                break;
            }

            // ---- clips
            case 0x22: {  // GetProperty
                const f64 index = rt_.toNumber(pop());
                const Value path = pop();
                DisplayObject* d = targetDisplay() ? targetDisplayObject(targetDisplay(), path, true)
                                                   : targetDisplayObject(baseDisplay(), path, false);
                const char* prop = std::isfinite(index) && index > -1 ? displayPropertyName(u32(index)) : nullptr;
                Value v;

                if (d && prop) getDisplayProperty(rt_, *d, prop, v);
                push(v);
                break;
            }
            case 0x23: {  // SetProperty
                const Value value = pop();
                const f64 index = rt_.toNumber(pop());
                const Value path = pop();
                DisplayObject* d = targetDisplay() ? targetDisplayObject(targetDisplay(), path, true)
                                                   : targetDisplayObject(baseDisplay(), path, false);
                const char* prop = std::isfinite(index) && index > -1 ? displayPropertyName(u32(index)) : nullptr;

                if (d && prop) setDisplayProperty(rt_, *d, prop, value);
                break;
            }
            case 0x24: {  // CloneSprite
                const i32 depth = rt_.toInt32(pop());
                const std::string name = rt_.toString(pop());
                const Value source = pop();

                if (DisplayObject* d = targetDisplayObject(targetOrRoot(), source, true))
                    duplicateClip(rt_, *d, name, depth);
                break;
            }
            case 0x25: {  // RemoveSprite
                const Value target = pop();
                if (DisplayObject* d = targetDisplayObject(targetOrRoot(), target, true)) {
                    removeClip(rt_, *d);
                    if (targetClip_ && !targetClip_->display()) setTargetClip(baseClip_);
                }

                break;
            }
            case 0x27: {  // StartDrag: no pointer in the HUD
                pop();
                const bool lock = rt_.toBoolean(pop());
                (void)lock;
                if (rt_.toBoolean(pop())) {
                    for (int i = 0; i < 4; i++) pop();
                }

                break;
            }
            case 0x28:  // EndDrag
                break;

            // ---- the rest
            case 0x30: {  // RandomNumber
                const i32 max = i32(rt_.toNumber(pop()));
                push(Value(max > 0 ? i32(rt_.random() % u32(max)) : 0));
                break;
            }
            case 0x34:  // GetTime: the wall clock in ms since the movie loaded (0xB21639)
                push(Value(f64(rt_.host().timer())));
                break;
            case 0x2D: {  // FSCommand2 (0xB1EC10): the count, the command, the arguments
                const i32 count = rt_.toInt32(pop());
                if (count < 1) break;
                const std::string command = rt_.toString(pop());
                std::vector<Value> args;
                for (i32 i = 1; i < count; i++) args.push_back(pop());
                if (rt_.traceLevel() >= 2)
                    Gear::trace(Gear::Channel::FireScript, "fire as: fscommand2 %s (%d args)\n", command.c_str(),
                                count - 1);
                push(rt_.host().fscommand2(rt_, command, args));

                break;
            }
            case 0x2A: {  // Throw: no try in the movies
                const Value v = pop();
                rt_.error("Throw: %s", describe(rt_, v).c_str());
                return Value();
            }
            case 0x8F:  // Try
            case 0x94:  // With
                rt_.error("action %s isn't implemented", actionName(op));
                return Value();
            default:
                rt_.error("unknown action %#x", op);
                break;
        }
    }

    return Value();
}

}  // namespace LyN::FIRe::ActionScript
