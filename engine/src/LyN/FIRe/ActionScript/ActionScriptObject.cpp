#include "FIRe/ActionScript/ActionScriptObject.h"

#include <algorithm>
#include <unordered_set>

#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"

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

}  // namespace LyN::FIRe::ActionScript
