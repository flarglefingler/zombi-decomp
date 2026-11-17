#include "FIRe/ActionScript/StageObject.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/Builtins/text_field_properties.h"
#include "FIRe/TextLayout.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/DisplayList/TextField.h"
#include "FIRe/Swf/SwfShape.h"
#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/ActionQueue.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "Gear/Logging/Trace.h"

// StageObject (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   StageObject.cpp                   (no class of its own)
//   DisplayBounds.cpp                 (no class of its own)
//   ExtendedEvents.cpp                (no class of its own)

namespace LyN::FIRe::ActionScript {

namespace {

std::string lower(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = char(std::tolower(u8(c)));
    return out;
}

// The display properties, in GetProperty / SetProperty's order (the SWF specification's), then
// FIRe's own from its table (0xD05028: forceframerate 22, blendMode 23, fireDPSId 24,
// fireRenderOptions 25)
constexpr const char* kProperties[] = {
    "_x",
    "_y",
    "_xscale",
    "_yscale",
    "_currentframe",
    "_totalframes",
    "_alpha",
    "_visible",
    "_width",
    "_height",
    "_rotation",
    "_target",
    "_framesloaded",
    "_name",
    "_droptarget",
    "_url",
    "_highquality",
    "_focusrect",
    "_soundbuftime",
    "_quality",
    "_xmouse",
    "_ymouse",
    "_forceframerate",
    "_blendmode",
    "_firedpsid",
    "_firerenderoptions",
};
constexpr u32 kPropertyCount = sizeof(kProperties) / sizeof(kProperties[0]);

i32 propertyIndex(const std::string& name) {
    if (name.empty() || name[0] != '_') return -1;
    const std::string l = lower(name);
    for (u32 i = 0; i < kPropertyCount; i++)
        if (l == kProperties[i]) return i32(i);

    return -1;
}

// Ruffle's property_coerce_to_number: undefined, null and NaN leave the property as it is
bool coerceNumber(Runtime& rt, const Value& v, f64& out) {
    if (v.isNullish()) return false;
    out = rt.toNumber(v);
    return !std::isnan(out);
}

// The tail of 0xAED0A0 (FIRe/Matrix.h): the matrix words from the script object's numbers,
// the translation kept, written without the refresh
void composeFromScript(DisplayObject& d, const DisplayObject::ScaleRotation& s) {
    d.setMatrixWords(matrixFromScaleRotation(d.matrix(), s));
    d.setScaleRotation(s);
    d.markScripted();
}

// _width and _height (0xAFDAE0 cases 8 and 9 -> 0xAED0A0). A text field's is its rectangle's. Any other
// node: the matrix is first set to the unit scale at the current angles (cos and sin of the kept
// angle and of angle + skew, as the tail does), its bounds in the parent are measured, and the new
// scales are the wanted size over that unit-scale size (times 100) for the axis set and the old size
// over it for the other; 0 where the unit-scale size is 0.
void setSize(Runtime& rt, DisplayObject& d, f64 value, bool width) {
    if (d.kind() == DisplayObject::Kind::TextField) {
        // a text field's rectangle (0xAFDAE0 cases 8 and 9 -> 0xAED0A0): the width or the height
        // from the rectangle's left or top edge, in whole twips, a negative one refused. The
        // rectangle is the field's own, after the auto-size has been applied to it (0xB17840, which
        // 0xAED0A0 calls first: it changes +0x198 for good), and the next layout applies it again
        // about the new one (docs/deviations.md T171)
        TextField& f = static_cast<TextField&>(d);
        if (value < 0) return;
        Rect r = rt.host().layout(f).bounds;
        const i32 tw = i32(std::clamp(value * 20.0, -2147483648.0, 2147483647.0));
        if (width)
            r.xMax = r.xMin + tw;
        else
            r.yMax = r.yMin + tw;
        f.setBounds(r);
        d.markScripted();

        return;
    }

    Rect before;
    if (!boundsInParent(rt, d, before)) before = Rect{};
    const f64 oldWidth = f64(before.xMax - before.xMin) / 20.0, oldHeight = f64(before.yMax - before.yMin) / 20.0;
    DisplayObject::ScaleRotation s = d.scaleRotation();
    d.setMatrixWords(unitScaleMatrix(d.matrix(), s));
    Rect measured;
    if (!boundsInParent(rt, d, measured)) measured = Rect{};
    const f64 unitWidth = f64(measured.xMax - measured.xMin) / 20.0,
              unitHeight = f64(measured.yMax - measured.yMin) / 20.0;
    if (width) {
        s.xscale = unitWidth == 0 ? 0.0 : (value / unitWidth) * 100.0;
        s.yscale = unitHeight == 0 ? 0.0 : (oldHeight / unitHeight) * 100.0;
    } else {
        s.xscale = unitWidth == 0 ? 0.0 : (oldWidth / unitWidth) * 100.0;
        s.yscale = unitHeight == 0 ? 0.0 : (value / unitHeight) * 100.0;
    }

    composeFromScript(d, s);
}

}  // namespace

// 0xAED0A0 cases 2, 3 and 10: the number is stored as it is and the matrix follows from it
void setScaleX(DisplayObject& d, f64 percent) {
    DisplayObject::ScaleRotation s = d.scaleRotation();
    s.xscale = percent;
    composeFromScript(d, s);
}

void setScaleY(DisplayObject& d, f64 percent) {
    DisplayObject::ScaleRotation s = d.scaleRotation();
    s.yscale = percent;
    composeFromScript(d, s);
}

void setRotation(DisplayObject& d, f64 degrees) {
    DisplayObject::ScaleRotation s = d.scaleRotation();
    s.rotation = degrees;
    composeFromScript(d, s);
}

StageObject::~StageObject() {
    if (display_ && display_->scriptObject() == this) display_->setScriptObject(nullptr);
}

MovieClip* StageObject::clip() const {
    return display_ && display_->kind() == DisplayObject::Kind::MovieClip ? static_cast<MovieClip*>(display_) : nullptr;
}

TextField* StageObject::textField() const {
    return display_ && display_->kind() == DisplayObject::Kind::TextField ? static_cast<TextField*>(display_) : nullptr;
}

Value objectOf(Runtime& rt, DisplayObject* d) {
    while (d && d->kind() != DisplayObject::Kind::MovieClip && d->kind() != DisplayObject::Kind::TextField)
        d = d->parent();
    return d ? Value(static_cast<Object*>(rt.objectFor(*d))) : Value();
}

DisplayObject* rootOf(DisplayObject* d) {
    while (d && d->parent()) d = d->parent();
    return d;
}

std::string displayPath(const DisplayObject& d) {
    if (!d.parent()) return "_level0";
    return displayPath(*d.parent()) + "." + d.name();
}

std::string slashPath(const DisplayObject& d) {
    if (!d.parent()) return "/";
    const std::string p = slashPath(*d.parent());
    return (p == "/" ? "" : p) + "/" + d.name();
}

DisplayObject* childNamed(DisplayObject* container, const std::string& name) {
    if (name.empty() || !container || container->kind() != DisplayObject::Kind::MovieClip) return nullptr;
    return static_cast<MovieClip*>(container)->childByName(name);
}

bool isDisplayProperty(const std::string& name) { return propertyIndex(name) >= 0; }

const char* displayPropertyName(u32 index) { return index < 22 ? kProperties[index] : nullptr; }

bool getDisplayProperty(Runtime& rt, DisplayObject& d, const std::string& name, Value& out) {
    const i32 i = propertyIndex(name);
    if (i < 0) return false;
    MovieClip* clip = d.kind() == DisplayObject::Kind::MovieClip ? static_cast<MovieClip*>(&d) : nullptr;
    switch (i) {
        case 0:
        case 1: {
            // a text field's _x and _y are where its rectangle's top-left corner is in the parent
            // (0xAF79F0: the corner through the matrix, point transform 0xB03BC0), the others'
            // the matrix's translation
            const Matrix& m = d.matrix();
            i32 v = i == 0 ? m.tx : m.ty;
            if (d.kind() == DisplayObject::Kind::TextField) {
                const Rect r = rt.host().layout(static_cast<TextField&>(d)).bounds;
                i32 cornerX = 0, cornerY = 0;
                m.apply(r.xMin, r.yMin, cornerX, cornerY);
                v = i == 0 ? cornerX : cornerY;
            }

            out = Value(f64(v) / 20.0);
            break;
        }
        case 2:
            out = Value(d.scaleRotation().xscale);
            break;
        case 3:
            out = Value(d.scaleRotation().yscale);
            break;
        case 4:
            out = clip ? Value(f64(clip->currentFrame() + 1)) : Value();
            break;
        case 5:
            out = clip ? Value(f64(clip->frameCount())) : Value();

            break;
        case 6:
            out = Value(f64(d.colorTransform().mult[3]) / 256.0 * 100.0);
            break;
        case 7:
            out = Value(d.visible());
            break;
        case 8:
        case 9: {
            Rect b;
            f64 v = 0;
            if (boundsInParent(rt, d, b)) v = (i == 8 ? b.xMax - b.xMin : b.yMax - b.yMin) / 20.0;
            out = Value(v);

            break;
        }
        case 10: {
            // 0xAF79F0 case 10: fmod(rotation, 360) brought into -180 to 180
            f64 degrees = std::fmod(d.scaleRotation().rotation, 360.0);
            if (degrees > 180.0)
                degrees -= 360.0;
            else if (degrees < -180.0)
                degrees += 360.0;
            out = Value(degrees);

            break;
        }
        case 11:
            out = Value(slashPath(d));
            break;
        case 12:
            out = clip ? Value(f64(clip->frameCount())) : Value();
            break;
        case 13:
            out = Value(d.name());
            break;
        case 14:
            out = Value("");
            break;
        case 15:
            out = Value("");
            break;  // [I] the movie's URL: FIRe's movies have none
        case 16:
            out = Value(1);

            break;
        case 17:
            out = Value(true);
            break;
        case 18:
            out = Value(5);
            break;
        case 19:
            out = Value("HIGH");
            break;
        case 20:
        case 21: {
            // 0xAF79F0 case 0x14 / 0x15: the pointer's position taken into the clip's own space
            // (0xAF90B0: the clips' matrices from the clip up to the root, then the stage's in
            // pixels, inverted), in twips, then / 20; 0 before any pointer event
            i32 lx = 0, ly = 0;
            if (!rt.host().pointerInto(d, lx, ly)) {
                out = Value(arith::made(0.0));
                break;
            }

            out = Value(arith::made(f64(i == 20 ? lx : ly) / 20.0));
            break;
        }
        case 24:
            out = d.fireDPSId().empty() ? Value() : Value(d.fireDPSId());
            break;
        default:
            out = Value();
            break;
    }

    return true;
}

bool setDisplayProperty(Runtime& rt, DisplayObject& d, const std::string& name, const Value& value) {
    const i32 i = propertyIndex(name);
    if (i < 0) return false;
    f64 n = 0;
    switch (i) {
        case 0:
        case 1:
            if (coerceNumber(rt, value, n)) {
                const Matrix& m = d.matrix();
                i32 target = toTwips(n);
                if (d.kind() == DisplayObject::Kind::TextField) {
                    // the rectangle's corner goes there (0xAFDAE0 case 0 / 1: the translation is the
                    // position less the corner's offset, the matrix's vector transform 0xB032E0)
                    const Rect r = rt.host().layout(static_cast<TextField&>(d)).bounds;
                    i32 offsetX = 0, offsetY = 0;
                    m.applyVector(r.xMin, r.yMin, offsetX, offsetY);
                    target = i32(u32(target) - u32(i == 0 ? offsetX : offsetY));
                }

                d.setTranslation(i == 0 ? target : m.tx, i == 1 ? target : m.ty);
                d.markScripted();
            }

            break;
        case 2:  // 0xAFDAE0 case 2 and 3: an infinite number changes nothing
            if (coerceNumber(rt, value, n) && !std::isinf(n)) setScaleX(d, n);
            break;
        case 3:
            if (coerceNumber(rt, value, n) && !std::isinf(n)) setScaleY(d, n);
            break;
        case 6:  // _alpha: the alpha multiplier in 8.8 (Ruffle's Fixed8::from_f64)
            if (coerceNumber(rt, value, n)) {
                if (std::isinf(n)) n = 0;
                ColorTransform c = d.colorTransform();
                c.mult[3] = i32(std::clamp(n / 100.0 * 256.0, -32768.0, 32767.0));
                d.setColorTransform(c);
                d.markAlphaScripted();  // 0xAFDAE0 case 6 sets the exe's +0xDC bit 0 (deviation 13)
            }

            break;
        case 7:  // _visible: a number (Flash 4's), "false" is NaN and changes nothing
            if (coerceNumber(rt, value, n)) d.setVisible(n != 0);
            break;
        case 8:
        case 9:
            if (coerceNumber(rt, value, n) && n >= 0.0) setSize(rt, d, n, i == 8);  // 0xAFDAE0 refuses a negative size
            break;
        case 10:
            if (coerceNumber(rt, value, n)) setRotation(d, n);  // stored as it is; the getter folds it into -180 to 180
            break;
        case 13:
            d.setName(rt.toString(value));
            break;
        case 24:  // 0xAFDFB0 case 0x18: unlink first, then register only a nonempty string
            rt.host().dpsUnregister(d);  // 0xC3A440 -> 0xAC34D0, including undefined / empty assignments
            d.setFireDPSId(value.isString() ? value.string() : std::string());
            if (value.isString() && !value.string().empty()) rt.host().dpsRegister(value.string(), d);
            break;
        default:
            break;  // read-only, or nothing in FIRe's player to change
    }

    return true;
}

bool StageObject::getLocal(Runtime& rt, const std::string& name, Value& out) {
    if (!display_) {
        if (coverageOn()) noteEvent("script: a removed clip's object read, " + name);  // the census of OT-0248
        return false;
    }

    if (!name.empty() && name[0] == '_') {
        // the path names (SWF 7+: case-sensitive)
        if (name == "_root") {
            out = objectOf(rt, rootOf(display_));
            return true;
        }

        if (name == "_parent") {
            out = display_->parent() ? objectOf(rt, display_->parent()) : Value();
            return true;
        }

        if (name == "_global") {
            out = Value(rt.global());
            return true;
        }

        if (name == "_level0" || name == "_flash0") {
            out = objectOf(rt, rootOf(display_));
            return true;
        }
    }

    if (DisplayObject* child = childNamed(display_, name)) {
        out = objectOf(rt, child);
        return true;
    }

    if (TextField* f = textField(); f && getTextFieldProperty(rt, *f, name, out)) return true;
    return getDisplayProperty(rt, *display_, name, out);
}

// Display properties win over the prototypes' properties when the object has none of its own
bool StageObject::setLocal(Runtime& rt, const std::string& name, const Value& value) {
    // a script setting a clip's onEnterFrame turns its enterFrame flag back on (0xAEDF9D)
    if (name == "onEnterFrame")
        if (MovieClip* c = clip()) c->setEnterFrameFlag(true);
    if (!display_ && coverageOn()) noteEvent("script: a removed clip's object set, " + name);
    if (!display_ || hasOwn(name)) return false;
    if (TextField* f = textField(); f && setTextFieldProperty(rt, *f, name, value)) return true;

    return setDisplayProperty(rt, *display_, name, value);
}

bool StageObject::hasLocal(Runtime& rt, const std::string& name) {
    if (!display_) return false;
    if (isDisplayProperty(name)) return true;
    if (textField() && isTextFieldProperty(name)) return true;
    if (childNamed(display_, name)) return true;

    return name == "_root" || name == "_parent" || name == "_global" || name == "_level0";
}

void StageObject::localKeys(std::vector<std::string>& keys) {
    MovieClip* c = clip();
    if (!c) return;
    for (auto it = c->children().rbegin(); it != c->children().rend(); ++it)
        if (!it->second->name().empty()) keys.push_back(it->second->name());
}

namespace {

Rect transformed(const Rect& r, const Matrix& m) {
    // the four corners through the matrix's integer point transform (0xB03BC0), the box of them
    i32 xs[4], ys[4];
    m.apply(r.xMin, r.yMin, xs[0], ys[0]);
    m.apply(r.xMax, r.yMin, xs[1], ys[1]);
    m.apply(r.xMin, r.yMax, xs[2], ys[2]);
    m.apply(r.xMax, r.yMax, xs[3], ys[3]);
    Rect out;
    out.xMin = *std::min_element(xs, xs + 4);
    out.xMax = *std::max_element(xs, xs + 4);
    out.yMin = *std::min_element(ys, ys + 4);
    out.yMax = *std::max_element(ys, ys + 4);

    return out;
}

void unite(Rect& a, const Rect& b, bool& any) {
    if (!any) {
        a = b;
        any = true;
        return;
    }

    a.xMin = std::min(a.xMin, b.xMin);
    a.yMin = std::min(a.yMin, b.yMin);
    a.xMax = std::max(a.xMax, b.xMax);
    a.yMax = std::max(a.yMax, b.yMax);
}

}  // namespace

bool ownBounds(Runtime& rt, DisplayObject& d, Rect& out) {
    switch (d.kind()) {
        case DisplayObject::Kind::Shape:
            out = static_cast<ShapeObject&>(d).shape().bounds;
            return true;
        case DisplayObject::Kind::TextField:
            out = rt.host().layout(static_cast<TextField&>(d)).bounds;
            return true;
        case DisplayObject::Kind::MorphShape:
            return false;
        case DisplayObject::Kind::MovieClip: {
            bool any = false;
            for (const auto& [depth, child] : static_cast<MovieClip&>(d).children()) {
                Rect b;
                if (boundsInParent(rt, *child, b)) unite(out, b, any);
            }

            return any;
        }
    }

    return false;
}

bool boundsInParent(Runtime& rt, DisplayObject& d, Rect& out) {
    Rect own;
    if (!ownBounds(rt, d, own)) return false;
    out = transformed(own, d.matrix());
    return true;
}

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
