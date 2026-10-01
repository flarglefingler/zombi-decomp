#include "fire/as/super_object.h"

#include "fire/as/runtime.h"

namespace fire::as {

namespace {
Value protoAbove(Object* thisObj, u8 depth) {
    Object* p = thisObj;
    for (u8 i = 0; i < depth && p; i++) p = p->proto().object();
    return p ? p->proto() : Value();
}
}  // namespace

SuperObject::SuperObject(Runtime& rt, Object* thisObj, u8 depth) : Object(protoAbove(thisObj, depth)), this_(thisObj), depth_(depth) {}

Object* SuperObject::baseProto(Runtime& rt) const {
    Object* p = this_;
    for (u8 i = 0; i < depth_ && p; i++) p = p->proto().object();
    return p;
}

Value SuperObject::construct(Runtime& rt, Args args) {
    Object* base = baseProto(rt);
    if (!base) return Value();
    const Value ctor = base->get(rt, "__constructor__");
    Function* f = ctor.object() ? ctor.object()->asFunction() : nullptr;
    if (!f) return Value();
    return f->call(rt, Value(this_), args, u8(depth_ + 1));
}

Value SuperObject::callMethod(Runtime& rt, const std::string& name, Args args) {
    Object* base = baseProto(rt);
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

}  // namespace fire::as
