#include "FIRe/ActionScript/SuperObject.h"

#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

// No `__proto__` of its own: what it reads comes from the level above's prototype, getters run
// with `this` (Ruffle's SuperObject::proto and get_opt)
SuperObject::SuperObject(Runtime&, Object* thisObj, u8 depth) : this_(thisObj), depth_(depth) {}

Object* SuperObject::baseProto() const {
    Object* p = this_;
    for (u8 i = 0; i < depth_ && p; i++) p = p->proto().object();
    return p;
}

bool SuperObject::getLocal(Runtime& rt, const std::string& name, Value& out) {
    Object* base = baseProto();
    Object* start = base ? base->proto().object() : nullptr;
    u8 depth = 0;

    return start && start->find(rt, name, Value(this_), out, depth, true);
}

bool SuperObject::hasLocal(Runtime& rt, const std::string& name) {
    Object* base = baseProto();
    Object* start = base ? base->proto().object() : nullptr;
    return start && start->has(rt, name);
}

Value SuperObject::construct(Runtime& rt, Args args) {
    Object* base = baseProto();
    if (!base) return Value();
    Value ctor;
    u8 depth = 0;
    if (!base->find(rt, "__constructor__", Value(base), ctor, depth, false)) return Value();  // no __resolve
    Function* f = ctor.object() ? ctor.object()->asFunction() : nullptr;
    if (!f) return Value();

    return f->callConstructor(rt, Value(this_), args, u8(depth_ + 1));  // (a native class its constructor)
}

Value SuperObject::callMethod(Runtime& rt, const std::string& name, Args args) {
    Object* base = baseProto();
    Object* start = base ? base->proto().object() : nullptr;
    if (!start) return Value();
    Value fn;
    u8 depth = 0;
    if (!start->find(rt, name, Value(this_), fn, depth, true)) return Value();
    Function* f = fn.object() ? fn.object()->asFunction() : nullptr;
    if (!f) return Value();

    return f->call(rt, Value(this_), args, u8(depth_ + depth + 1));
}

void SuperObject::trace(Tracer& t) {
    Object::trace(t);
    t.mark(this_);
}

}  // namespace LyN::FIRe::ActionScript
