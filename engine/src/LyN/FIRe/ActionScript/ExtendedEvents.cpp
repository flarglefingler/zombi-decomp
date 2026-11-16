#include "FIRe/ActionScript/ExtendedEvents.h"

#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/ActionQueue.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "Gear/Logging/Trace.h"

namespace LyN::FIRe::ActionScript {

// The bootstrap's ExtendedEvents (0xCFE390, decoded in docs/formats/fire.md 8.5): an object, its
// __resolve(name) making ExtendedEvents[name] = {} and filling it through ASnative(2400, 0)
// (0xB0F7E0 -> 0xB0F380), then returning it. ASSetPropFlags(ExtendedEvents.__resolve, null, 7)
// flags the function's own properties, so __resolve itself stays an ordinary member.
void ExtendedEvents::install(Runtime& rt, Object* global) {
    object_ = rt.makeObject();
    global->define("ExtendedEvents", Value(object_), kDontEnum);
    rt.defineMethod(
        object_, "__resolve",
        [this](Runtime& rt, const Value&, Args args) -> Value {
            const std::string name = rt.toString(arg(args, 0));
            resolve(rt, name);
            return object_->get(rt, name);
        },
        0);
}

// 0xB0F380: a name already registered is left as it is; a new one gets its record and its event
// object with addListener and removeListener bound to the record (0xB0F600, flags 7)
ExtendedEvents::Event* ExtendedEvents::resolve(Runtime& rt, const std::string& name) {
    for (auto& e : events_)
        if (!e->dead && e->name == name) return e.get();
    events_.push_back(std::make_unique<Event>());
    Event* e = events_.back().get();
    e->name = name;
    e->object = rt.makeObject();
    rt.defineMethod(
        e->object, "addListener",
        [this, e](Runtime& rt, const Value&, Args args) -> Value {
            Object* target = arg(args, 0).object();
            return Value(target ? addListener(e, target) : false);
        },
        kDontEnum | kDontDelete | kReadOnly);
    rt.defineMethod(
        e->object, "removeListener",
        [this, e](Runtime& rt, const Value&, Args args) -> Value {
            Object* target = arg(args, 0).object();
            return Value(target ? removeListener(rt, e, target) : false);
        },
        kDontEnum | kDontDelete | kReadOnly);
    object_->set(rt, name, Value(e->object));
    if (rt.traceLevel() >= 2) Gear::trace(Gear::Channel::FireScript, "fire as: ExtendedEvents.%s\n", name.c_str());

    return e;
}

// 0xB0F580 -> 0xB0F4E0: a listener once per event (a second add changes nothing)
bool ExtendedEvents::addListener(Event* e, Object* target) {
    if (e->dead) return false;
    for (const Listener& l : listeners_)
        if (l.event == e && l.target == target) return true;
    listeners_.push_back({e, target});
    e->refs++;

    return true;
}

// 0xB0FE80 -> 0xB0FD90: the listener gone; the event's last one gone, ExtendedEvents[name] is
// deleted (0xB0FF00) and the record freed
bool ExtendedEvents::removeListener(Runtime& rt, Event* e, Object* target) {
    for (size_t i = 0; i < listeners_.size(); i++) {
        if (listeners_[i].event == e && listeners_[i].target == target) {
            listeners_.erase(listeners_.begin() + i);
            if (--e->refs == 0) {
                object_->remove(rt, e->name);
                e->dead = true;
            }

            return true;
        }
    }

    return false;
}

// 0xB0FA70: the event's record by name (0xB0F890); each listener entry, by index up to the count
// at the start, gets onEvent with the arguments as strings (0xB0F8E0), at once when no script is
// running (0xAF2050 -> 0xAF4400)
bool ExtendedEvents::dispatch(Runtime& rt, const std::string& name, const std::vector<std::string>& args) {
    Event* e = nullptr;
    for (auto& ev : events_)
        if (!ev->dead && ev->name == name) e = ev.get();
    if (!e) return false;
    std::vector<Value> values;
    for (const std::string& a : args) values.emplace_back(a);
    bool called = false;
    const size_t count = listeners_.size();
    for (size_t i = 0; i < count && i < listeners_.size(); i++) {
        if (listeners_[i].event != e) continue;
        Object* target = listeners_[i].target;
        if (rt.traceLevel() >= 2)
            Gear::trace(Gear::Channel::FireScript, "fire as: event %s -> onEvent(%zu args)\n", name.c_str(),
                        args.size());
        target->callMethod(rt, "onEvent", values);
        called = true;
    }

    // [I] what the handlers queued (a goto's frame scripts) runs before the call returns
    rt.queue().run(rt);
    return called;
}

std::vector<std::pair<std::string, size_t>> ExtendedEvents::events() const {
    std::vector<std::pair<std::string, size_t>> out;
    for (const auto& e : events_)
        if (!e->dead) out.push_back({e->name, e->refs});
    return out;
}

void ExtendedEvents::trace(Tracer& t) {
    t.mark(object_);
    for (const auto& e : events_) t.mark(e->object);
    for (const Listener& l : listeners_) t.mark(l.target);
}

}  // namespace LyN::FIRe::ActionScript
