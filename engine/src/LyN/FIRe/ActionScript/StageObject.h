#pragma once

#include <string>
#include <memory>
#include <vector>

#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/Swf/Records.h"
#include "Gear/Types.h"

// StageObject (header): ExtendedEvents.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   StageObject.h                     (no class of its own)
//   DisplayBounds.h                   (no class of its own)
//   ExtendedEvents.h                  ExtendedEvents

namespace LyN::FIRe::ActionScript {

class Object;
class Runtime;
class Tracer;

}  // namespace LyN::FIRe::ActionScript

namespace LyN::FIRe {
class DisplayObject;
class MovieClip;
class TextField;
}  // namespace LyN::FIRe

// The script object of a display object (a movie clip or a text field; docs/formats/fire.md 8.5):
// besides its own properties, it answers the path names (_root, _parent, _global, _levelN), its
// children by instance name and the display properties (_x, _y, _alpha... and FIRe's
// _fireDPSId), in Flash 8's order (Ruffle's stage_object.rs, MIT, read for it). It outlives its
// display object when the scripts keep it: then it has none and answers only its properties.
namespace LyN::FIRe::ActionScript {

class StageObject : public Object {
public:
    StageObject(Value proto, DisplayObject* display) : Object(std::move(proto)), display_(display) {}
    ~StageObject() override;
    Class cls() const override { return Class::Stage; }

    DisplayObject* display() const { return display_; }
    MovieClip* clip() const;            // the display object if it's a movie clip
    TextField* textField() const;       // ... a text field
    void detach() { display_ = nullptr; }  // the display object is gone

protected:
    bool getLocal(Runtime& rt, const std::string& name, Value& out) override;
    bool setLocal(Runtime& rt, const std::string& name, const Value& value) override;
    bool hasLocal(Runtime& rt, const std::string& name) override;
    void localKeys(std::vector<std::string>& keys) override;

private:
    DisplayObject* display_;
};

// The script object of a display object, or its parent's for one without (a shape)
Value objectOf(Runtime& rt, DisplayObject* display);

// _level0.a.b (TargetPath, String(clip)) and /a/b (_target)
std::string displayPath(const DisplayObject& d);
std::string slashPath(const DisplayObject& d);
DisplayObject* rootOf(DisplayObject* d);

// A child of a clip by instance name (SWF 7+: case-sensitive), the lowest depth first
DisplayObject* childNamed(DisplayObject* container, const std::string& name);

// The display properties by name ("_x"; never case-sensitive) or by GetProperty / SetProperty's
// index (the SWF specification's order, _x 0 ... _ymouse 21); false if there's no such property
bool getDisplayProperty(Runtime& rt, DisplayObject& d, const std::string& name, Value& out);
bool setDisplayProperty(Runtime& rt, DisplayObject& d, const std::string& name, const Value& value);
bool isDisplayProperty(const std::string& name);
const char* displayPropertyName(u32 index);  // nullptr past the table

// The scale and rotation properties' setters (0xAED0A0 cases 2, 3 and 10): the number is kept as it
// is, in percent or degrees, and the matrix is rebuilt from it in 16.16 with the exe's sines
void setScaleX(DisplayObject& d, f64 percent);
void setScaleY(DisplayObject& d, f64 percent);
void setRotation(DisplayObject& d, f64 degrees);

}  // namespace LyN::FIRe::ActionScript

namespace LyN::FIRe::ActionScript {}  // namespace LyN::FIRe::ActionScript

namespace LyN::FIRe {
class DisplayObject;
}

// A display object's bounds for _width and _height (twips): a shape's DefineShape rectangle, a
// text field's (fitted to its text when it sizes itself), a clip's children's united, each in its
// parent's space through its matrix. [I] Flash 8's rules as Ruffle has them (bounds of the
// "script" kind, MIT); FIRe's bounds code isn't traced.
namespace LyN::FIRe::ActionScript {

class Runtime;

// In the object's own space; false when it has nothing (an empty clip)
bool ownBounds(Runtime& rt, DisplayObject& d, Rect& out);

// Through its matrix, in its parent's space
bool boundsInParent(Runtime& rt, DisplayObject& d, Rect& out);

}  // namespace LyN::FIRe::ActionScript

namespace LyN::FIRe::ActionScript {

// FIRe's ExtendedEvents (docs/formats/fire.md 3, 8.5): how the gamecode's events reach a movie.
// `_global.ExtendedEvents` makes, on first use of a name (its `__resolve`), an event object with
// `addListener` and `removeListener` (DontEnum | DontDelete | ReadOnly) bound to the event's
// record (the bootstrap at 0xCFE390, its ASnative 2400: 0xB0F7E0 -> 0xB0F380 -> 0xB0F600). The
// interface's event call (0x6E5540 -> 0xAB2A80 -> 0xB0FA70) gives each listener of the event, in
// the order they were added, `onEvent(arguments...)`, every argument a string (0xB0F8E0).
// removeListener drops a listener; the last one gone, the event's member is deleted (0xB0FD90,
// 0xB0FF00).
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
