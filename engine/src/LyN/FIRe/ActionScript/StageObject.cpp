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

// The script side of the display list (docs/formats/fire.md 8.5, 3):
//   StageObject      the script object of a display object (a movie clip or a text field): it answers the path
//                    names (_root, _parent...), its children by instance name and the display properties (_x,
//                    _width, _visible...), with the setters of the scale, rotation and size behind them.
//   ownBounds / boundsInParent
//                    a display object's bounds in its own space and in its parent's (for _width and _height).
//   ExtendedEvents   FIRe's listener table: how the gamecode's events reach a movie's scripts.
// Was: StageObject.cpp / StageObject.h, DisplayBounds.cpp / DisplayBounds.h, ExtendedEvents.cpp / ExtendedEvents.h.

namespace LyN::FIRe::ActionScript {

namespace {

std::string lower(const std::string& text) {
    std::string out = text;
    for (char& character : out) character = char(std::tolower(u8(character)));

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

// The index of each property in the table above (the SWF specification's numbers, then FIRe's)
enum DisplayPropertyIndex : i32 {
    kPropertyX = 0,
    kPropertyY = 1,
    kPropertyXScale = 2,
    kPropertyYScale = 3,
    kPropertyCurrentFrame = 4,
    kPropertyTotalFrames = 5,
    kPropertyAlpha = 6,
    kPropertyVisible = 7,
    kPropertyWidth = 8,
    kPropertyHeight = 9,
    kPropertyRotation = 10,
    kPropertyTarget = 11,
    kPropertyFramesLoaded = 12,
    kPropertyName = 13,
    kPropertyDropTarget = 14,
    kPropertyUrl = 15,
    kPropertyHighQuality = 16,
    kPropertyFocusRect = 17,
    kPropertySoundBufferTime = 18,
    kPropertyQuality = 19,
    kPropertyMouseX = 20,
    kPropertyMouseY = 21,
    kPropertyForceFrameRate = 22,
    kPropertyBlendMode = 23,
    kPropertyFireDpsId = 24,
    kPropertyFireRenderOptions = 25,
};

static_assert(kPropertyCount == kPropertyFireRenderOptions + 1);

// GetProperty / SetProperty's own numbers are 0 to 21 (_x ... _ymouse); FIRe's four past them have no number
constexpr u32 kSwfPropertyCount = 22;

// Units of the properties: a pixel is 20 twips, _alpha is a percent over the 8.8 multiplier (256 is 1.0)
constexpr f64 kTwipsPerPixel = 20.0;
constexpr f64 kPercent = 100.0;
constexpr f64 kAlphaMultiplierOne = 256.0;

// The range a script number is clamped to on its way to the exe's integers: a twips count is an i32, the
// alpha multiplier (8.8) an i16's range
constexpr f64 kTwipsMin = -2147483648.0;
constexpr f64 kTwipsMax = 2147483647.0;
constexpr f64 kAlphaMultiplierMin = -32768.0;
constexpr f64 kAlphaMultiplierMax = 32767.0;

// _rotation reads back folded into -180 to 180 degrees
constexpr f64 kHalfTurnDegrees = 180.0;
constexpr f64 kFullTurnDegrees = 360.0;

// The answers of the properties FIRe's player has no state for: Flash's defaults
constexpr i32 kHighQualityHigh = 1;  // _highquality: 1 is high (0 low, 2 best)
constexpr i32 kDefaultSoundBufferTime = 5;  // _soundbuftime: Flash's default, in seconds

// The ExtendedEvents' log lines are printed from this trace level on
constexpr int kTraceLevelDetailed = 2;

i32 propertyIndex(const std::string& name) {
    if (name.empty() || name[0] != '_') return -1;

    const std::string lowered = lower(name);
    for (u32 i = 0; i < kPropertyCount; i++)
        if (lowered == kProperties[i]) return i32(i);

    return -1;
}

// Ruffle's property_coerce_to_number: undefined, null and NaN leave the property as it is
bool coerceNumber(Runtime& rt, const Value& value, f64& out) {
    if (value.isNullish()) return false;

    out = rt.toNumber(value);

    return !std::isnan(out);
}

// The tail of 0xAED0A0 (FIRe/Matrix.h): the matrix words from the script object's numbers,
// the translation kept, written without the refresh
void composeFromScript(DisplayObject& display, const DisplayObject::ScaleRotation& scaleRotation) {
    display.setMatrixWords(matrixFromScaleRotation(display.matrix(), scaleRotation));
    display.setScaleRotation(scaleRotation);
    display.markScripted();
}

// _width and _height (0xAFDAE0 cases 8 and 9 -> 0xAED0A0). A text field's is its rectangle's. Any other
// node: the matrix is first set to the unit scale at the current angles (cos and sin of the kept
// angle and of angle + skew, as the tail does), its bounds in the parent are measured, and the new
// scales are the wanted size over that unit-scale size (times 100) for the axis set and the old size
// over it for the other; 0 where the unit-scale size is 0.
void setSize(Runtime& rt, DisplayObject& display, f64 value, bool width) {
    if (display.kind() == DisplayObject::Kind::TextField) {
        // a text field's rectangle (0xAFDAE0 cases 8 and 9 -> 0xAED0A0): the width or the height
        // from the rectangle's left or top edge, in whole twips, a negative one refused. The
        // rectangle is the field's own, after the auto-size has been applied to it (0xB17840, which
        // 0xAED0A0 calls first: it changes +0x198 for good), and the next layout applies it again
        // about the new one (docs/deviations.md T171)
        TextField& field = static_cast<TextField&>(display);
        if (value < 0) return;

        Rect rect = rt.host().layout(field).bounds;
        const i32 twips = i32(std::clamp(value * kTwipsPerPixel, kTwipsMin, kTwipsMax));
        if (width)
            rect.xMax = rect.xMin + twips;
        else
            rect.yMax = rect.yMin + twips;

        field.setBounds(rect);
        display.markScripted();

        return;
    }

    Rect before;
    if (!boundsInParent(rt, display, before)) before = Rect{};

    const f64 oldWidth = f64(before.xMax - before.xMin) / kTwipsPerPixel;
    const f64 oldHeight = f64(before.yMax - before.yMin) / kTwipsPerPixel;

    DisplayObject::ScaleRotation scaleRotation = display.scaleRotation();
    display.setMatrixWords(unitScaleMatrix(display.matrix(), scaleRotation));

    Rect measured;
    if (!boundsInParent(rt, display, measured)) measured = Rect{};

    const f64 unitWidth = f64(measured.xMax - measured.xMin) / kTwipsPerPixel;
    const f64 unitHeight = f64(measured.yMax - measured.yMin) / kTwipsPerPixel;

    if (width) {
        scaleRotation.xscale = unitWidth == 0 ? 0.0 : (value / unitWidth) * kPercent;
        scaleRotation.yscale = unitHeight == 0 ? 0.0 : (oldHeight / unitHeight) * kPercent;
    } else {
        scaleRotation.xscale = unitWidth == 0 ? 0.0 : (oldWidth / unitWidth) * kPercent;
        scaleRotation.yscale = unitHeight == 0 ? 0.0 : (value / unitHeight) * kPercent;
    }

    composeFromScript(display, scaleRotation);
}

}  // namespace

// 0xAED0A0 cases 2, 3 and 10: the number is stored as it is and the matrix follows from it
void setScaleX(DisplayObject& display, f64 percent) {
    DisplayObject::ScaleRotation scaleRotation = display.scaleRotation();
    scaleRotation.xscale = percent;
    composeFromScript(display, scaleRotation);
}

void setScaleY(DisplayObject& display, f64 percent) {
    DisplayObject::ScaleRotation scaleRotation = display.scaleRotation();
    scaleRotation.yscale = percent;
    composeFromScript(display, scaleRotation);
}

void setRotation(DisplayObject& display, f64 degrees) {
    DisplayObject::ScaleRotation scaleRotation = display.scaleRotation();
    scaleRotation.rotation = degrees;
    composeFromScript(display, scaleRotation);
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

Value objectOf(Runtime& rt, DisplayObject* display) {
    while (display && display->kind() != DisplayObject::Kind::MovieClip &&
           display->kind() != DisplayObject::Kind::TextField)
        display = display->parent();

    return display ? Value(static_cast<Object*>(rt.objectFor(*display))) : Value();
}

DisplayObject* rootOf(DisplayObject* display) {
    while (display && display->parent()) display = display->parent();

    return display;
}

std::string displayPath(const DisplayObject& display) {
    if (!display.parent()) return "_level0";

    return displayPath(*display.parent()) + "." + display.name();
}

std::string slashPath(const DisplayObject& display) {
    if (!display.parent()) return "/";

    const std::string parentPath = slashPath(*display.parent());

    return (parentPath == "/" ? "" : parentPath) + "/" + display.name();
}

DisplayObject* childNamed(DisplayObject* container, const std::string& name) {
    if (name.empty() || !container || container->kind() != DisplayObject::Kind::MovieClip) return nullptr;

    return static_cast<MovieClip*>(container)->childByName(name);
}

bool isDisplayProperty(const std::string& name) { return propertyIndex(name) >= 0; }

const char* displayPropertyName(u32 index) { return index < kSwfPropertyCount ? kProperties[index] : nullptr; }

bool getDisplayProperty(Runtime& rt, DisplayObject& display, const std::string& name, Value& out) {
    const i32 property = propertyIndex(name);
    if (property < 0) return false;

    MovieClip* clip = display.kind() == DisplayObject::Kind::MovieClip ? static_cast<MovieClip*>(&display) : nullptr;

    switch (property) {
        case kPropertyX:
        case kPropertyY: {
            // a text field's _x and _y are where its rectangle's top-left corner is in the parent
            // (0xAF79F0: the corner through the matrix, point transform 0xB03BC0), the others'
            // the matrix's translation
            const Matrix& matrix = display.matrix();
            i32 position = property == kPropertyX ? matrix.tx : matrix.ty;
            if (display.kind() == DisplayObject::Kind::TextField) {
                const Rect rect = rt.host().layout(static_cast<TextField&>(display)).bounds;
                i32 cornerX = 0;
                i32 cornerY = 0;

                matrix.apply(rect.xMin, rect.yMin, cornerX, cornerY);
                position = property == kPropertyX ? cornerX : cornerY;
            }

            out = Value(f64(position) / kTwipsPerPixel);
            break;
        }
        case kPropertyXScale:
            out = Value(display.scaleRotation().xscale);
            break;
        case kPropertyYScale:
            out = Value(display.scaleRotation().yscale);
            break;
        case kPropertyCurrentFrame:
            out = clip ? Value(f64(clip->currentFrame() + 1)) : Value();
            break;
        case kPropertyTotalFrames:
            out = clip ? Value(f64(clip->frameCount())) : Value();

            break;
        case kPropertyAlpha:
            out = Value(f64(display.colorTransform().mult[3]) / kAlphaMultiplierOne * kPercent);
            break;
        case kPropertyVisible:
            out = Value(display.visible());
            break;
        case kPropertyWidth:
        case kPropertyHeight: {
            Rect bounds;
            f64 size = 0;
            if (boundsInParent(rt, display, bounds))
                size = (property == kPropertyWidth ? bounds.xMax - bounds.xMin : bounds.yMax - bounds.yMin) /
                       kTwipsPerPixel;
            out = Value(size);

            break;
        }
        case kPropertyRotation: {
            // 0xAF79F0 case 10: fmod(rotation, 360) brought into -180 to 180
            f64 degrees = std::fmod(display.scaleRotation().rotation, kFullTurnDegrees);
            if (degrees > kHalfTurnDegrees)
                degrees -= kFullTurnDegrees;
            else if (degrees < -kHalfTurnDegrees)
                degrees += kFullTurnDegrees;
            out = Value(degrees);

            break;
        }
        case kPropertyTarget:
            out = Value(slashPath(display));
            break;
        case kPropertyFramesLoaded:
            out = clip ? Value(f64(clip->frameCount())) : Value();
            break;
        case kPropertyName:
            out = Value(display.name());
            break;
        case kPropertyDropTarget:
            out = Value("");
            break;
        case kPropertyUrl:
            // [I] the movie's URL: FIRe's movies have none
            out = Value("");
            break;
        case kPropertyHighQuality:
            out = Value(kHighQualityHigh);

            break;
        case kPropertyFocusRect:
            out = Value(true);
            break;
        case kPropertySoundBufferTime:
            out = Value(kDefaultSoundBufferTime);

            break;
        case kPropertyQuality:
            out = Value("HIGH");
            break;
        case kPropertyMouseX:
        case kPropertyMouseY: {
            // 0xAF79F0 case 0x14 / 0x15: the pointer's position taken into the clip's own space
            // (0xAF90B0: the clips' matrices from the clip up to the root, then the stage's in
            // pixels, inverted), in twips, then / 20; 0 before any pointer event
            i32 localX = 0;
            i32 localY = 0;
            if (!rt.host().pointerInto(display, localX, localY)) {
                out = Value(arith::made(0.0));
                break;
            }

            out = Value(arith::made(f64(property == kPropertyMouseX ? localX : localY) / kTwipsPerPixel));
            break;
        }
        case kPropertyFireDpsId:
            out = display.fireDPSId().empty() ? Value() : Value(display.fireDPSId());
            break;
        default:
            out = Value();
            break;
    }

    return true;
}

bool setDisplayProperty(Runtime& rt, DisplayObject& display, const std::string& name, const Value& value) {
    const i32 property = propertyIndex(name);
    if (property < 0) return false;

    f64 number = 0;
    switch (property) {
        case kPropertyX:
        case kPropertyY:
            if (coerceNumber(rt, value, number)) {
                const Matrix& matrix = display.matrix();
                i32 target = toTwips(number);
                if (display.kind() == DisplayObject::Kind::TextField) {
                    // the rectangle's corner goes there (0xAFDAE0 case 0 / 1: the translation is the
                    // position less the corner's offset, the matrix's vector transform 0xB032E0)
                    const Rect rect = rt.host().layout(static_cast<TextField&>(display)).bounds;
                    i32 offsetX = 0;
                    i32 offsetY = 0;

                    matrix.applyVector(rect.xMin, rect.yMin, offsetX, offsetY);
                    target = i32(u32(target) - u32(property == kPropertyX ? offsetX : offsetY));
                }

                display.setTranslation(property == kPropertyX ? target : matrix.tx,
                                       property == kPropertyY ? target : matrix.ty);
                display.markScripted();
            }

            break;
        case kPropertyXScale:  // 0xAFDAE0 case 2 and 3: an infinite number changes nothing
            if (coerceNumber(rt, value, number) && !std::isinf(number)) setScaleX(display, number);
            break;
        case kPropertyYScale:
            if (coerceNumber(rt, value, number) && !std::isinf(number)) setScaleY(display, number);
            break;
        case kPropertyAlpha:  // _alpha: the alpha multiplier in 8.8 (Ruffle's Fixed8::from_f64)
            if (coerceNumber(rt, value, number)) {
                if (std::isinf(number)) number = 0;

                ColorTransform transform = display.colorTransform();
                transform.mult[3] =
                    i32(std::clamp(number / kPercent * kAlphaMultiplierOne, kAlphaMultiplierMin, kAlphaMultiplierMax));
                display.setColorTransform(transform);
                display.markAlphaScripted();  // 0xAFDAE0 case 6 sets the exe's +0xDC bit 0 (deviation 13)
            }

            break;
        case kPropertyVisible:  // _visible: a number (Flash 4's), "false" is NaN and changes nothing
            if (coerceNumber(rt, value, number)) display.setVisible(number != 0);
            break;
        case kPropertyWidth:
        case kPropertyHeight:
            // 0xAFDAE0 refuses a negative size
            if (coerceNumber(rt, value, number) && number >= 0.0)
                setSize(rt, display, number, property == kPropertyWidth);
            break;
        case kPropertyRotation:
            // stored as it is; the getter folds it into -180 to 180
            if (coerceNumber(rt, value, number)) setRotation(display, number);
            break;
        case kPropertyName:
            display.setName(rt.toString(value));
            break;
        case kPropertyFireDpsId:  // 0xAFDFB0 case 0x18: unlink first, then register only a nonempty string
            rt.host().dpsUnregister(display);  // 0xC3A440 -> 0xAC34D0, including undefined / empty assignments
            display.setFireDPSId(value.isString() ? value.string() : std::string());
            if (value.isString() && !value.string().empty()) rt.host().dpsRegister(value.string(), display);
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

    if (TextField* field = textField(); field && getTextFieldProperty(rt, *field, name, out)) return true;

    return getDisplayProperty(rt, *display_, name, out);
}

// Display properties win over the prototypes' properties when the object has none of its own
bool StageObject::setLocal(Runtime& rt, const std::string& name, const Value& value) {
    // a script setting a clip's onEnterFrame turns its enterFrame flag back on (0xAEDF9D)
    if (name == "onEnterFrame")
        if (MovieClip* movieClip = clip()) movieClip->setEnterFrameFlag(true);

    if (!display_ && coverageOn()) noteEvent("script: a removed clip's object set, " + name);
    if (!display_ || hasOwn(name)) return false;
    if (TextField* field = textField(); field && setTextFieldProperty(rt, *field, name, value)) return true;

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
    MovieClip* movieClip = clip();
    if (!movieClip) return;

    for (auto it = movieClip->children().rbegin(); it != movieClip->children().rend(); ++it)
        if (!it->second->name().empty()) keys.push_back(it->second->name());
}

namespace {

// A rectangle has four corners
constexpr size_t kCornerCount = 4;

Rect transformed(const Rect& rect, const Matrix& matrix) {
    // the four corners through the matrix's integer point transform (0xB03BC0), the box of them
    i32 xs[kCornerCount];
    i32 ys[kCornerCount];
    matrix.apply(rect.xMin, rect.yMin, xs[0], ys[0]);
    matrix.apply(rect.xMax, rect.yMin, xs[1], ys[1]);
    matrix.apply(rect.xMin, rect.yMax, xs[2], ys[2]);
    matrix.apply(rect.xMax, rect.yMax, xs[3], ys[3]);

    Rect out;
    out.xMin = *std::min_element(xs, xs + kCornerCount);
    out.xMax = *std::max_element(xs, xs + kCornerCount);
    out.yMin = *std::min_element(ys, ys + kCornerCount);
    out.yMax = *std::max_element(ys, ys + kCornerCount);

    return out;
}

void unite(Rect& united, const Rect& added, bool& any) {
    if (!any) {
        united = added;
        any = true;
        return;
    }

    united.xMin = std::min(united.xMin, added.xMin);
    united.yMin = std::min(united.yMin, added.yMin);
    united.xMax = std::max(united.xMax, added.xMax);
    united.yMax = std::max(united.yMax, added.yMax);
}

}  // namespace

bool ownBounds(Runtime& rt, DisplayObject& display, Rect& out) {
    switch (display.kind()) {
        case DisplayObject::Kind::Shape:
            out = static_cast<ShapeObject&>(display).shape().bounds;
            return true;
        case DisplayObject::Kind::TextField:
            out = rt.host().layout(static_cast<TextField&>(display)).bounds;
            return true;
        case DisplayObject::Kind::MorphShape:
            return false;
        case DisplayObject::Kind::MovieClip: {
            bool any = false;
            for (const auto& [depth, child] : static_cast<MovieClip&>(display).children()) {
                Rect childBounds;
                if (boundsInParent(rt, *child, childBounds)) unite(out, childBounds, any);
            }

            return any;
        }
    }

    return false;
}

bool boundsInParent(Runtime& rt, DisplayObject& display, Rect& out) {
    Rect own;
    if (!ownBounds(rt, display, own)) return false;

    out = transformed(own, display.matrix());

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
    for (auto& existing : events_)
        if (!existing->dead && existing->name == name) return existing.get();

    events_.push_back(std::make_unique<Event>());

    Event* event = events_.back().get();
    event->name = name;
    event->object = rt.makeObject();
    rt.defineMethod(
        event->object, "addListener",
        [this, event](Runtime& rt, const Value&, Args args) -> Value {
            Object* target = arg(args, 0).object();

            return Value(target ? addListener(event, target) : false);
        },
        kDontEnum | kDontDelete | kReadOnly);
    rt.defineMethod(
        event->object, "removeListener",
        [this, event](Runtime& rt, const Value&, Args args) -> Value {
            Object* target = arg(args, 0).object();

            return Value(target ? removeListener(rt, event, target) : false);
        },
        kDontEnum | kDontDelete | kReadOnly);
    object_->set(rt, name, Value(event->object));

    if (rt.traceLevel() >= kTraceLevelDetailed)
        Gear::trace(Gear::Channel::FireScript, "fire as: ExtendedEvents.%s\n", name.c_str());

    return event;
}

// 0xB0F580 -> 0xB0F4E0: a listener once per event (a second add changes nothing)
bool ExtendedEvents::addListener(Event* event, Object* target) {
    if (event->dead) return false;

    for (const Listener& listener : listeners_)
        if (listener.event == event && listener.target == target) return true;

    listeners_.push_back({event, target});
    event->refs++;

    return true;
}

// 0xB0FE80 -> 0xB0FD90: the listener gone; the event's last one gone, ExtendedEvents[name] is
// deleted (0xB0FF00) and the record freed
bool ExtendedEvents::removeListener(Runtime& rt, Event* event, Object* target) {
    for (size_t i = 0; i < listeners_.size(); i++) {
        if (listeners_[i].event == event && listeners_[i].target == target) {
            listeners_.erase(listeners_.begin() + i);
            if (--event->refs == 0) {
                object_->remove(rt, event->name);
                event->dead = true;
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
    Event* event = nullptr;
    for (auto& candidate : events_)
        if (!candidate->dead && candidate->name == name) event = candidate.get();

    if (!event) return false;

    std::vector<Value> values;
    for (const std::string& argument : args) values.emplace_back(argument);

    bool called = false;
    const size_t count = listeners_.size();
    for (size_t i = 0; i < count && i < listeners_.size(); i++) {
        if (listeners_[i].event != event) continue;

        Object* target = listeners_[i].target;
        if (rt.traceLevel() >= kTraceLevelDetailed)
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
    for (const auto& event : events_)
        if (!event->dead) out.push_back({event->name, event->refs});

    return out;
}

void ExtendedEvents::trace(Tracer& tracer) {
    tracer.mark(object_);
    for (const auto& event : events_) tracer.mark(event->object);
    for (const Listener& listener : listeners_) tracer.mark(listener.target);
}

}  // namespace LyN::FIRe::ActionScript
