#include "FIRe/ActionScript/Scope.h"

#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"

namespace LyN::FIRe::ActionScript {

namespace {
bool removedClip(Object* o) {
    return o && o->cls() == Object::Class::Stage && !static_cast<StageObject*>(o)->display();
}
}  // namespace

Scope* Scope::withTarget(Runtime& rt, Scope* scope, Object* clip) {
    if (!scope) return nullptr;
    if (scope->kind_ == Kind::Target) return rt.heap().make<Scope>(scope->parent_, Kind::Target, clip);
    return rt.heap().make<Scope>(withTarget(rt, scope->parent_, clip), scope->kind_, scope->object_);
}

Value Scope::resolve(Runtime& rt, const std::string& name, Object** holder, Object* removed) {
    for (Scope* s = this; s; s = s->parent_) {
        Object* o = removedClip(s->object_) ? removed : s->object_;
        if (o && o->has(rt, name)) {
            if (holder) *holder = o;
            return o->get(rt, name);
        }
    }

    if (holder) *holder = nullptr;
    return Value();
}

void Scope::set(Runtime& rt, const std::string& name, const Value& value, Object* removed) {
    const bool gone = removedClip(object_);
    if (!gone && (kind_ == Kind::Target || object_->has(rt, name))) {
        object_->set(rt, name, value);
    } else if (parent_) {
        parent_->set(rt, name, value, removed);
    } else {
        object_->set(rt, name, value);
    }
}

void Scope::defineLocal(Runtime& rt, const std::string& name, const Value& value) {
    if (kind_ == Kind::With && parent_ && !object_->hasOwn(name)) {
        parent_->defineLocal(rt, name, value);
        return;
    }

    object_->set(rt, name, value);
}

bool Scope::remove(Runtime& rt, const std::string& name) {
    for (Scope* s = this; s; s = s->parent_)
        if (s->object_->has(rt, name)) return s->object_->remove(rt, name);
    return false;
}

void Scope::trace(Tracer& t) {
    t.mark(parent_);
    t.mark(object_);
}

}  // namespace LyN::FIRe::ActionScript
