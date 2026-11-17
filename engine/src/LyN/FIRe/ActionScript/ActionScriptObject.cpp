#include "FIRe/ActionScript/ActionScriptObject.h"

#include <algorithm>
#include <unordered_set>
#include <string>

#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/Activation.h"

// ActionScriptObject (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ActionScriptObject.cpp            (no class of its own)
//   ArrayObject.cpp                   (no class of its own)
//   SuperObject.cpp                   (no class of its own)
//   Function.cpp                      (no class of its own)
//   Scope.cpp                         (no class of its own)

namespace LyN::FIRe::ActionScript {

Property* PropertyMap::find(const std::string& name) {
    auto it = index_.find(name);
    return it == index_.end() ? nullptr : &entries_[it->second].second;
}

const Property* PropertyMap::find(const std::string& name) const {
    auto it = index_.find(name);
    return it == index_.end() ? nullptr : &entries_[it->second].second;
}

Property& PropertyMap::insert(const std::string& name) {
    auto it = index_.find(name);
    if (it != index_.end()) return entries_[it->second].second;
    index_.emplace(name, u32(entries_.size()));
    entries_.emplace_back(name, Property{});

    return entries_.back().second;
}

bool PropertyMap::erase(const std::string& name) {
    auto it = index_.find(name);
    if (it == index_.end()) return false;
    const u32 i = it->second;
    entries_.erase(entries_.begin() + i);
    index_.erase(it);
    for (auto& [n, idx] : index_)
        if (idx > i) idx--;

    return true;
}

Object::Object(Value proto) {
    if (!proto.isUndefined()) define("__proto__", std::move(proto), kDontEnum | kDontDelete);
}

Function* Object::asFunction() { return isFunction() ? static_cast<Function*>(this) : nullptr; }

void Object::define(const std::string& name, Value value, u8 attributes) {
    Property& p = props_.insert(name);
    p = Property{};
    p.value = std::move(value);
    p.attributes = attributes;
}

void Object::defineVirtual(const std::string& name, Function* getter, Function* setter, u8 attributes) {
    Property& p = props_.insert(name);
    p = Property{};
    p.isVirtual = true;
    p.getter = getter;
    p.setter = setter;
    p.attributes = attributes;
}

Value Object::proto() const {
    const Property* p = props_.find("__proto__");
    return p && !p->isVirtual ? p->value : Value();
}

Value Object::get(Runtime& rt, const std::string& name) {
    Value out;
    u8 depth = 0;
    if (find(rt, name, Value(this), out, depth, true)) return out;
    return Value();
}

// Ruffle's search_prototype (core/src/avm1/object.rs, MIT): each object of the chain, its virtual
// property's getter (run with the original `this`), its stored property, its display members;
// at the end the chain's __resolve, called with the name
bool Object::find(Runtime& rt, const std::string& name, const Value& thisVal, Value& out, u8& depth, bool resolve) {
    Object* o = this;
    depth = 0;
    while (o) {
        if (depth == 255) {
            rt.error("prototype chain too deep looking up '%s'", name.c_str());
            return false;
        }

        if (const Property* p = o->props_.find(name)) {
            if (p->isVirtual) {
                out = p->getter ? p->getter->call(rt, thisVal, {}, depth) : Value();
            } else {
                out = p->value;
            }

            return true;
        }

        if (o->getLocal(rt, name, out)) return true;
        o = o->proto().object();
        depth++;
    }

    if (resolve && name != "__resolve") {
        Value fn;
        u8 d = 0;
        if (find(rt, "__resolve", thisVal, fn, d, false)) {
            if (Function* f = fn.object() ? fn.object()->asFunction() : nullptr) {
                const Value arg(name);
                out = f->call(rt, thisVal, std::span<const Value>(&arg, 1), 0);
                depth = 0;
                return true;
            }
        }
    }

    return false;
}

// Ruffle's Object::set and ScriptObject::set_local (MIT): a virtual setter on the prototype chain
// takes the value when the object has no such property of its own; otherwise the object's own
// members (a clip's display properties, an array's length), then its own property, unless it's
// read-only. A clip's display property comes first [V: FIRe's SetMember, 0xB1F7F0, sets a name
// 0xAF7FC0 finds in the display properties' table on a clip (0xAFDFB0) before the ordinary
// properties (0xAEDB20)]: the movies' hud.common.FireDPDId puts a virtual _fireDPSId on its
// prototype, and the ids its clips are given reach the host (0xC3A150) all the same
void Object::set(Runtime& rt, const std::string& name, const Value& value) {
    if (name.empty()) return;
    const Value thisVal(this);
    const bool displayProperty =
        cls() == Class::Stage && static_cast<StageObject*>(this)->display() && isDisplayProperty(name);

    if (!hasOwn(name) && !displayProperty) {
        for (Object* o = this; o; o = o->proto().object()) {
            const Property* p = o->props_.find(name);
            if (p && p->isVirtual) {
                // without a setter, the value goes nowhere (no own property shadows the getter)
                if (Function* setter = p->setter) setter->call(rt, thisVal, std::span<const Value>(&value, 1), 0);
                return;
            }
        }
    }

    if (setLocal(rt, name, value)) return;
    if (Property* p = props_.find(name)) {
        if (p->isVirtual) {
            if (p->setter) p->setter->call(rt, thisVal, std::span<const Value>(&value, 1), 0);
            return;
        }

        if (p->attributes & kReadOnly) return;
        p->value = value;
        return;
    }

    props_.insert(name).value = value;
}

bool Object::has(Runtime& rt, const std::string& name) {
    for (Object* o = this; o; o = o->proto().object())
        if (o->props_.find(name) || o->hasLocal(rt, name)) return true;
    return false;
}

bool Object::remove(Runtime& rt, const std::string& name) {
    const Property* p = props_.find(name);
    if (!p || (p->attributes & kDontDelete)) return false;
    props_.erase(name);
    return true;
}

// Ruffle's get_keys (core/src/avm1/object/script_object.rs, MIT): the prototype's keys that the
// object doesn't have, then its own, the most recent first, then a clip's named children from
// the highest depth down
std::vector<std::string> Object::keys(Runtime& rt, bool includeHidden) {
    std::vector<std::string> out;
    if (Object* p = proto().object()) {
        if (p != this)
            for (std::string& k : p->keys(rt, includeHidden))
                if (!props_.find(k)) out.push_back(std::move(k));
    }

    const auto& entries = props_.entries();
    for (size_t i = entries.size(); i-- > 0;)
        if (includeHidden || entries[i].second.enumerable()) out.push_back(entries[i].first);
    localKeys(out);

    return out;
}

Value Object::callMethod(Runtime& rt, const std::string& name, std::span<const Value> args) {
    Value fn;
    u8 depth = 0;
    const Value thisVal(this);

    if (!find(rt, name, thisVal, fn, depth, true)) return Value();
    Function* f = fn.object() ? fn.object()->asFunction() : nullptr;
    if (!f) return Value();

    // a method found on the object itself runs as if found on its prototype
    return f->call(rt, thisVal, args, std::max<u8>(depth, 1));
}

void Object::trace(Tracer& t) {
    for (const auto& [name, p] : props_.entries()) {
        t.mark(p.value);
        t.mark(p.getter);
        t.mark(p.setter);
    }

    for (Object* i : interfaces_) t.mark(i);
}

ArrayObject::ArrayObject(Value proto) : Object(std::move(proto)) {
    define("length", Value(0), kDontEnum | kDontDelete);
}

i32 arrayIndex(const std::string& name) {
    if (name.empty() || name.size() > 10) return -1;
    if (name.size() > 1 && name[0] == '0') return -1;
    i64 v = 0;
    for (char c : name) {
        if (c < '0' || c > '9') return -1;
        v = v * 10 + (c - '0');
    }

    return v > 0x7FFFFFFF ? -1 : i32(v);
}

bool ArrayObject::setLocal(Runtime& rt, const std::string& name, const Value& value) {
    if (name == "length") {
        const i32 newLength = rt.toInt32(value);
        const Property* old = properties().find("length");
        if (old && old->value.isNumber()) {
            const i32 oldLength = ActionScript::toInt32(old->value.number());

            // deleted as `delete` does: a DontDelete element stays (Ruffle's set_length, MIT)
            for (i32 i = std::max(newLength, 0); i < oldLength; i++) {
                const Property* e = properties().find(std::to_string(i));
                if (e && !(e->attributes & kDontDelete)) properties().erase(std::to_string(i));
            }
        }

        return false;  // then stored
    }

    const i32 index = arrayIndex(name);
    if (index >= 0) {
        const Property* len = properties().find("length");
        const i32 length = len && len->value.isNumber() ? ActionScript::toInt32(len->value.number()) : 0;
        if (index >= length) properties().insert("length").value = Value(f64(index) + 1);
    }

    return false;
}

i32 arrayLength(Runtime& rt, Object* o) { return rt.toInt32(o->get(rt, "length")); }

void setArrayLength(Runtime& rt, Object* o, i32 length) { o->set(rt, "length", Value(length)); }

Value arrayElement(Runtime& rt, Object* o, i32 index) { return o->get(rt, std::to_string(index)); }

void setArrayElement(Runtime& rt, Object* o, i32 index, const Value& value) {
    o->set(rt, std::to_string(index), value);
}

void deleteArrayElement(Runtime& rt, Object* o, i32 index) { o->remove(rt, std::to_string(index)); }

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

// Ruffle's FunctionObject::construct (core/src/avm1/function.rs, MIT): the new object's
// __proto__ is the function's `prototype`; `__constructor__` (DontEnum) is the function (SWF 7+
// don't set `constructor`); a script constructor's return value is ignored
Value Function::construct(Runtime& rt, Args args) {
    Object* object = rt.heap().make<Object>(get(rt, "prototype"));
    object->define("__constructor__", Value(this), kDontEnum);
    if (rt.swfVersion() < 7) object->define("constructor", Value(this), kDontEnum);
    const Value result = callConstructor(rt, Value(object), args, 1);

    return nativeConstructor() ? result : Value(object);
}

void Function::constructOn(Runtime& rt, Object* object, Args args, u8 depth) {
    object->define("__constructor__", Value(this), kDontEnum);
    if (rt.swfVersion() < 7) object->define("constructor", Value(this), kDontEnum);
    callConstructor(rt, Value(object), args, depth);
}

Value NativeFunction::call(Runtime& rt, const Value& thisVal, Args args, u8 depth) {
    calls_++;
    if (coverage().enabled) signatures_[callSignature(thisVal, args)]++;
    return fn_ ? fn_(rt, thisVal, args) : Value();
}

Value NativeFunction::callConstructor(Runtime& rt, const Value& thisVal, Args args, u8 depth) {
    return ctor_ ? ctor_(rt, thisVal, args) : call(rt, thisVal, args, depth);
}

Value ScriptFunction::call(Runtime& rt, const Value& thisVal, Args args, u8 depth) {
    return Activation::runFunction(rt, *this, thisVal, args, depth);
}

void ScriptFunction::trace(Tracer& t) {
    Function::trace(t);
    t.mark(scope_);
    t.mark(baseClip_);
}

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
