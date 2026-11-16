#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Gear/Core/Types.h"

// FIRe's ExtendedEvents (docs/formats/fire.md 3, 8.5): how the gamecode's events reach a movie.
// `_global.ExtendedEvents` makes, on first use of a name (its `__resolve`), an event object with
// `addListener` and `removeListener` (DontEnum | DontDelete | ReadOnly) bound to the event's
// record (the bootstrap at 0xCFE390, its ASnative 2400: 0xB0F7E0 -> 0xB0F380 -> 0xB0F600). The
// interface's event call (0x6E5540 -> 0xAB2A80 -> 0xB0FA70) gives each listener of the event, in
// the order they were added, `onEvent(arguments...)`, every argument a string (0xB0F8E0).
// removeListener drops a listener; the last one gone, the event's member is deleted (0xB0FD90,
// 0xB0FF00).
namespace LyN::FIRe::ActionScript {

class Object;
class Runtime;
class Tracer;

class ExtendedEvents {
public:
    // _global.ExtendedEvents
    void install(Runtime& rt, Object* global);

    // The gamecode's event: true when a listener was called
    bool dispatch(Runtime& rt, const std::string& name, const std::vector<std::string>& args);

    // The events a movie listens to, with their listener counts (the tool's listing)
    std::vector<std::pair<std::string, size_t>> events() const;
    void trace(Tracer& t);

private:
    struct Event {
        std::string name;
        Object* object = nullptr;  // ExtendedEvents[name]
        u32 refs = 0;              // the listeners (the record's +4 count, 0xB0F4E0)
        bool dead = false;         // its last listener removed (FIRe frees the record) [I: inert]
    };

    struct Listener {
        Event* event;
        Object* target;
    };

    Event* resolve(Runtime& rt, const std::string& name);
    bool addListener(Event* event, Object* target);
    bool removeListener(Runtime& rt, Event* event, Object* target);

    Object* object_ = nullptr;
    std::vector<std::unique_ptr<Event>> events_;
    std::vector<Listener> listeners_;
};

}  // namespace LyN::FIRe::ActionScript
