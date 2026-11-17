#include "FIRe/ActionScript/ActionScriptObject.h"

#include <algorithm>
#include <unordered_set>
#include <string>

#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/Activation.h"

// The ActionScript object model's code, in the order of the header:
//   PropertyMap and Object   the properties, the prototype chain, get / set / has / delete / for-in (Ruffle's rules),
//   ArrayObject              the Array's `length` and index bookkeeping, and the array-like helpers,
//   SuperObject              `super` (constructor call and method call one prototype level up),
//   Function                 `new` and the constructor call; NativeFunction and ScriptFunction's call and trace,
//   Scope                    the scope chain: resolve, set, defineLocal, delete.
// Was: ActionScriptObject.cpp / ArrayObject.cpp / SuperObject.cpp / Function.cpp / Scope.cpp.
// Specified by docs/formats/fire.md 8.5 to 8.10 as the comments below cite.

namespace LyN::FIRe::ActionScript {

namespace {

// The prototype depth is counted in a u8 (the `depth` that `super` is told); a chain this long stops the lookup
// [I] (a guard of ours: the movies' chains are a few levels deep)
constexpr u8 kPrototypeDepthLimit = 255;

// An Array index is a decimal integer of at most this many digits, and at most 2^31 - 1 (an i32) [I]
constexpr size_t kMaxArrayIndexDigits = 10;
constexpr i64 kMaxArrayIndex = 0x7FFFFFFF;
constexpr i64 kDecimalBase = 10;

// SWF versions before this set `constructor` on a new object (SWF 7+ set only __constructor__: see Function::construct)
constexpr u8 kFirstSwfVersionWithoutConstructorProperty = 7;

}  // namespace

Property* PropertyMap::find(const std::string& name) {
    auto found = index_.find(name);
    return found == index_.end() ? nullptr : &entries_[found->second].second;
}

const Property* PropertyMap::find(const std::string& name) const {
    auto found = index_.find(name);
    return found == index_.end() ? nullptr : &entries_[found->second].second;
}

Property& PropertyMap::insert(const std::string& name) {
    auto found = index_.find(name);
    if (found != index_.end()) return entries_[found->second].second;

    index_.emplace(name, u32(entries_.size()));
    entries_.emplace_back(name, Property{});

    return entries_.back().second;
}

bool PropertyMap::erase(const std::string& name) {
    auto found = index_.find(name);
    if (found == index_.end()) return false;

    const u32 erasedPosition = found->second;
    entries_.erase(entries_.begin() + erasedPosition);
    index_.erase(found);

    // the entries after it move one place down
    for (auto& [entryName, position] : index_)
        if (position > erasedPosition) position--;

    return true;
}

Object::Object(Value proto) {
    if (!proto.isUndefined()) define("__proto__", std::move(proto), kDontEnum | kDontDelete);
}

Function* Object::asFunction() { return isFunction() ? static_cast<Function*>(this) : nullptr; }

void Object::define(const std::string& name, Value value, u8 attributes) {
    Property& property = props_.insert(name);
    property = Property{};
    property.value = std::move(value);
    property.attributes = attributes;
}

void Object::defineVirtual(const std::string& name, Function* getter, Function* setter, u8 attributes) {
    Property& property = props_.insert(name);
    property = Property{};
    property.isVirtual = true;
    property.getter = getter;
    property.setter = setter;
    property.attributes = attributes;
}

Value Object::proto() const {
    const Property* property = props_.find("__proto__");
    return property && !property->isVirtual ? property->value : Value();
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
    Object* current = this;
    depth = 0;

    while (current) {
        if (depth == kPrototypeDepthLimit) {
            rt.error("prototype chain too deep looking up '%s'", name.c_str());
            return false;
        }

        if (const Property* property = current->props_.find(name)) {
            if (property->isVirtual) {
                out = property->getter ? property->getter->call(rt, thisVal, {}, depth) : Value();
            } else {
                out = property->value;
            }

            return true;
        }

        if (current->getLocal(rt, name, out)) return true;

        current = current->proto().object();
        depth++;
    }

    if (resolve && name != "__resolve") {
        Value resolver;
        u8 resolverDepth = 0;

        if (find(rt, "__resolve", thisVal, resolver, resolverDepth, false)) {
            if (Function* resolveFunction = resolver.object() ? resolver.object()->asFunction() : nullptr) {
                const Value nameArgument(name);
                out = resolveFunction->call(rt, thisVal, std::span<const Value>(&nameArgument, 1), 0);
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
        for (Object* level = this; level; level = level->proto().object()) {
            const Property* property = level->props_.find(name);
            if (property && property->isVirtual) {
                // without a setter, the value goes nowhere (no own property shadows the getter)
                if (Function* setter = property->setter)
                    setter->call(rt, thisVal, std::span<const Value>(&value, 1), 0);
                return;
            }
        }
    }

    if (setLocal(rt, name, value)) return;

    if (Property* property = props_.find(name)) {
        if (property->isVirtual) {
            if (property->setter) property->setter->call(rt, thisVal, std::span<const Value>(&value, 1), 0);
            return;
        }

        if (property->attributes & kReadOnly) return;

        property->value = value;
        return;
    }

    props_.insert(name).value = value;
}

bool Object::has(Runtime& rt, const std::string& name) {
    for (Object* level = this; level; level = level->proto().object())
        if (level->props_.find(name) || level->hasLocal(rt, name)) return true;
    return false;
}

bool Object::remove(Runtime& rt, const std::string& name) {
    const Property* property = props_.find(name);
    if (!property || (property->attributes & kDontDelete)) return false;

    props_.erase(name);

    return true;
}

// Ruffle's get_keys (core/src/avm1/object/script_object.rs, MIT): the prototype's keys that the
// object doesn't have, then its own, the most recent first, then a clip's named children from
// the highest depth down
std::vector<std::string> Object::keys(Runtime& rt, bool includeHidden) {
    std::vector<std::string> out;

    if (Object* prototype = proto().object()) {
        if (prototype != this)
            for (std::string& key : prototype->keys(rt, includeHidden))
                if (!props_.find(key)) out.push_back(std::move(key));
    }

    const auto& entries = props_.entries();
    for (size_t i = entries.size(); i-- > 0;)
        if (includeHidden || entries[i].second.enumerable()) out.push_back(entries[i].first);

    localKeys(out);

    return out;
}

Value Object::callMethod(Runtime& rt, const std::string& name, std::span<const Value> args) {
    Value method;
    u8 depth = 0;
    const Value thisVal(this);

    if (!find(rt, name, thisVal, method, depth, true)) return Value();

    Function* function = method.object() ? method.object()->asFunction() : nullptr;
    if (!function) return Value();

    // a method found on the object itself runs as if found on its prototype
    return function->call(rt, thisVal, args, std::max<u8>(depth, 1));
}

void Object::trace(Tracer& tracer) {
    for (const auto& [name, property] : props_.entries()) {
        tracer.mark(property.value);
        tracer.mark(property.getter);
        tracer.mark(property.setter);
    }

    for (Object* implemented : interfaces_) tracer.mark(implemented);
}

ArrayObject::ArrayObject(Value proto) : Object(std::move(proto)) {
    define("length", Value(0), kDontEnum | kDontDelete);
}

i32 arrayIndex(const std::string& name) {
    if (name.empty() || name.size() > kMaxArrayIndexDigits) return -1;
    if (name.size() > 1 && name[0] == '0') return -1;

    i64 index = 0;
    for (char character : name) {
        if (character < '0' || character > '9') return -1;
        index = index * kDecimalBase + (character - '0');
    }

    return index > kMaxArrayIndex ? -1 : i32(index);
}

bool ArrayObject::setLocal(Runtime& rt, const std::string& name, const Value& value) {
    if (name == "length") {
        const i32 newLength = rt.toInt32(value);
        const Property* oldLengthProperty = properties().find("length");

        if (oldLengthProperty && oldLengthProperty->value.isNumber()) {
            const i32 oldLength = ActionScript::toInt32(oldLengthProperty->value.number());

            // deleted as `delete` does: a DontDelete element stays (Ruffle's set_length, MIT)
            for (i32 i = std::max(newLength, 0); i < oldLength; i++) {
                const Property* element = properties().find(std::to_string(i));
                if (element && !(element->attributes & kDontDelete)) properties().erase(std::to_string(i));
            }
        }

        return false;  // then stored
    }

    const i32 index = arrayIndex(name);
    if (index >= 0) {
        const Property* lengthProperty = properties().find("length");
        const i32 length = lengthProperty && lengthProperty->value.isNumber()
                               ? ActionScript::toInt32(lengthProperty->value.number())
                               : 0;

        if (index >= length) properties().insert("length").value = Value(f64(index) + 1);
    }

    return false;
}

i32 arrayLength(Runtime& rt, Object* object) { return rt.toInt32(object->get(rt, "length")); }

void setArrayLength(Runtime& rt, Object* object, i32 length) { object->set(rt, "length", Value(length)); }

Value arrayElement(Runtime& rt, Object* object, i32 index) { return object->get(rt, std::to_string(index)); }

void setArrayElement(Runtime& rt, Object* object, i32 index, const Value& value) {
    object->set(rt, std::to_string(index), value);
}

void deleteArrayElement(Runtime& rt, Object* object, i32 index) { object->remove(rt, std::to_string(index)); }

// No `__proto__` of its own: what it reads comes from the level above's prototype, getters run
// with `this` (Ruffle's SuperObject::proto and get_opt)
SuperObject::SuperObject(Runtime&, Object* thisObj, u8 depth) : this_(thisObj), depth_(depth) {}

Object* SuperObject::baseProto() const {
    Object* level = this_;
    for (u8 i = 0; i < depth_ && level; i++) level = level->proto().object();

    return level;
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

    Value constructor;
    u8 depth = 0;
    if (!base->find(rt, "__constructor__", Value(base), constructor, depth, false)) return Value();  // no __resolve

    Function* function = constructor.object() ? constructor.object()->asFunction() : nullptr;
    if (!function) return Value();

    return function->callConstructor(rt, Value(this_), args, u8(depth_ + 1));  // (a native class its constructor)
}

Value SuperObject::callMethod(Runtime& rt, const std::string& name, Args args) {
    Object* base = baseProto();
    Object* start = base ? base->proto().object() : nullptr;
    if (!start) return Value();

    Value method;
    u8 depth = 0;
    if (!start->find(rt, name, Value(this_), method, depth, true)) return Value();

    Function* function = method.object() ? method.object()->asFunction() : nullptr;
    if (!function) return Value();

    return function->call(rt, Value(this_), args, u8(depth_ + depth + 1));
}

void SuperObject::trace(Tracer& tracer) {
    Object::trace(tracer);
    tracer.mark(this_);
}

// Ruffle's FunctionObject::construct (core/src/avm1/function.rs, MIT): the new object's
// __proto__ is the function's `prototype`; `__constructor__` (DontEnum) is the function (SWF 7+
// don't set `constructor`); a script constructor's return value is ignored
Value Function::construct(Runtime& rt, Args args) {
    Object* object = rt.heap().make<Object>(get(rt, "prototype"));
    object->define("__constructor__", Value(this), kDontEnum);
    if (rt.swfVersion() < kFirstSwfVersionWithoutConstructorProperty)
        object->define("constructor", Value(this), kDontEnum);

    const Value result = callConstructor(rt, Value(object), args, 1);

    return nativeConstructor() ? result : Value(object);
}

void Function::constructOn(Runtime& rt, Object* object, Args args, u8 depth) {
    object->define("__constructor__", Value(this), kDontEnum);
    if (rt.swfVersion() < kFirstSwfVersionWithoutConstructorProperty)
        object->define("constructor", Value(this), kDontEnum);

    callConstructor(rt, Value(object), args, depth);
}

Value NativeFunction::call(Runtime& rt, const Value& thisVal, Args args, u8 depth) {
    calls_++;
    if (coverage().enabled) signatures_[callSignature(thisVal, args)]++;

    return callback_ ? callback_(rt, thisVal, args) : Value();
}

Value NativeFunction::callConstructor(Runtime& rt, const Value& thisVal, Args args, u8 depth) {
    return constructorCallback_ ? constructorCallback_(rt, thisVal, args) : call(rt, thisVal, args, depth);
}

Value ScriptFunction::call(Runtime& rt, const Value& thisVal, Args args, u8 depth) {
    return Activation::runFunction(rt, *this, thisVal, args, depth);
}

void ScriptFunction::trace(Tracer& tracer) {
    Function::trace(tracer);
    tracer.mark(scope_);
    tracer.mark(baseClip_);
}

namespace {
bool removedClip(Object* object) {
    return object && object->cls() == Object::Class::Stage && !static_cast<StageObject*>(object)->display();
}
}  // namespace

Scope* Scope::withTarget(Runtime& rt, Scope* scope, Object* clip) {
    if (!scope) return nullptr;
    if (scope->kind_ == Kind::Target) return rt.heap().make<Scope>(scope->parent_, Kind::Target, clip);

    return rt.heap().make<Scope>(withTarget(rt, scope->parent_, clip), scope->kind_, scope->object_);
}

Value Scope::resolve(Runtime& rt, const std::string& name, Object** holder, Object* removed) {
    for (Scope* link = this; link; link = link->parent_) {
        Object* candidate = removedClip(link->object_) ? removed : link->object_;
        if (candidate && candidate->has(rt, name)) {
            if (holder) *holder = candidate;
            return candidate->get(rt, name);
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
    for (Scope* link = this; link; link = link->parent_)
        if (link->object_->has(rt, name)) return link->object_->remove(rt, name);
    return false;
}

void Scope::trace(Tracer& tracer) {
    tracer.mark(parent_);
    tracer.mark(object_);
}

}  // namespace LyN::FIRe::ActionScript
