#include "fire/as/stage_object.h"
#include "fire/as/coverage.h"

#include "fire/as/arithmetic.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "fire/as/builtins/text_field_properties.h"
#include "fire/as/conversions.h"
#include "fire/as/display_bounds.h"
#include "fire/text_layout.h"
#include "fire/as/runtime.h"
#include "fire/display_list/movie_clip.h"
#include "fire/display_list/text_field.h"

namespace fire::as {

namespace {

constexpr f64 kPi = 3.14159265358979323846;

std::string lower(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = char(std::tolower(u8(c)));
    return out;
}

// The display properties, in GetProperty / SetProperty's order (the SWF specification's), then
// FIRe's own from its table (0xD05028: forceframerate 22, blendMode 23, fireDPSId 24,
// fireRenderOptions 25)
constexpr const char* kProperties[] = {
    "_x",           "_y",         "_xscale",   "_yscale",      "_currentframe", "_totalframes",      "_alpha",
    "_visible",     "_width",     "_height",   "_rotation",    "_target",       "_framesloaded",     "_name",
    "_droptarget",  "_url",       "_highquality", "_focusrect", "_soundbuftime", "_quality",         "_xmouse",
    "_ymouse",      "_forceframerate", "_blendmode", "_firedpsid", "_firerenderoptions",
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

// Flash keeps positions in whole twips: Ruffle's Twips::from_pixels truncates (MIT)
f32 toTwips(f64 px) {
    const f64 t = px * 20.0;
    if (t >= 2147483647.0) return 2147483647.0f;
    if (t <= -2147483648.0) return -2147483648.0f;
    return f32(i32(t));
}

void setScaleX(DisplayObject& d, f64 value) {
    DisplayObject::ScaleRotation s = d.scaleRotation();
    s.xscale = value;
    if (std::isnan(value)) value = 0;
    f64 rot = s.rotation * kPi / 180.0;
    if (std::isnan(rot)) rot = 0;
    Matrix m = d.matrix();
    m.a = f32(std::cos(rot) * value / 100.0);
    m.b = f32(std::sin(rot) * value / 100.0);
    d.setMatrix(m);
    d.setScaleRotation(s);
    d.markScripted();
}

void setScaleY(DisplayObject& d, f64 value) {
    DisplayObject::ScaleRotation s = d.scaleRotation();
    s.yscale = value;
    if (std::isnan(value)) value = 0;
    f64 rot = s.rotation * kPi / 180.0;
    if (std::isnan(rot)) rot = 0;
    Matrix m = d.matrix();
    m.c = f32(-std::sin(rot + s.skew) * value / 100.0);
    m.d = f32(std::cos(rot + s.skew) * value / 100.0);
    d.setMatrix(m);
    d.setScaleRotation(s);
    d.markScripted();
}

void setRotation(DisplayObject& d, f64 degrees) {
    d.markScripted();
    DisplayObject::ScaleRotation s = d.scaleRotation();
    s.rotation = degrees;
    if (!std::isnan(degrees)) {
        const f64 r = degrees * kPi / 180.0;
        Matrix m = d.matrix();
        m.a = f32(s.xscale / 100.0 * std::cos(r));
        m.b = f32(s.xscale / 100.0 * std::sin(r));
        m.c = f32(s.yscale / 100.0 * -std::sin(r + s.skew));
        m.d = f32(s.yscale / 100.0 * std::cos(r + s.skew));
        d.setMatrix(m);
    }
    d.setScaleRotation(s);
}

// Ruffle's set_width / set_height (core/src/display_object.rs, MIT): the scales that give the
// axis-aligned box that size, with Flash's handling of rotated objects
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
    Rect b;
    if (!ownBounds(rt, d, b)) b = Rect{};
    const f64 w = (b.xMax - b.xMin) / 20.0, h = (b.yMax - b.yMin) / 20.0;
    const DisplayObject::ScaleRotation s = d.scaleRotation();
    const f64 prevX = s.xscale / 100.0, prevY = s.yscale / 100.0;
    const f64 cosv = std::fabs(std::cos(s.rotation * kPi / 180.0)), sinv = std::fabs(std::sin(s.rotation * kPi / 180.0));
    f64 nx, ny;
    if (width) {
        const f64 aspect = h / w;
        const f64 tx = w != 0 ? value / w : 0, ty = w != 0 ? value / h : 0;
        nx = aspect * (cosv * tx + sinv * ty) / ((cosv + aspect * sinv) * (aspect * cosv + sinv));
        ny = (sinv * prevX + aspect * cosv * prevY) / (aspect * cosv + sinv);
    } else {
        const f64 aspect = w / h;
        const f64 tx = h != 0 ? value / w : 0, ty = h != 0 ? value / h : 0;
        nx = (aspect * cosv * prevX + sinv * prevY) / (aspect * cosv + sinv);
        ny = aspect * (sinv * tx + cosv * ty) / ((cosv + aspect * sinv) * (aspect * cosv + sinv));
    }
    if (!std::isfinite(nx)) nx = 0;
    if (!std::isfinite(ny)) ny = 0;
    setScaleX(d, nx * 100.0);
    setScaleY(d, ny * 100.0);
}

}  // namespace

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
            f64 v = i == 0 ? f64(m.tx) : f64(m.ty);
            if (d.kind() == DisplayObject::Kind::TextField) {
                const Rect r = rt.host().layout(static_cast<TextField&>(d)).bounds;
                v = i == 0 ? f64(m.a) * r.xMin + f64(m.c) * r.yMin + m.tx : f64(m.b) * r.xMin + f64(m.d) * r.yMin + m.ty;
                v = f64(std::llround(v));
            }
            out = Value(v / 20.0);
            break;
        }
        case 2: out = Value(d.scaleRotation().xscale); break;
        case 3: out = Value(d.scaleRotation().yscale); break;
        case 4: out = clip ? Value(f64(clip->currentFrame() + 1)) : Value(); break;
        case 5: out = clip ? Value(f64(clip->frameCount())) : Value(); break;
        case 6: out = Value(f64(d.colorTransform().mult[3]) / 256.0 * 100.0); break;
        case 7: out = Value(d.visible()); break;
        case 8:
        case 9: {
            Rect b;
            f64 v = 0;
            if (boundsInParent(rt, d, b)) v = (i == 8 ? b.xMax - b.xMin : b.yMax - b.yMin) / 20.0;
            out = Value(v);
            break;
        }
        case 10: out = Value(d.scaleRotation().rotation); break;
        case 11: out = Value(slashPath(d)); break;
        case 12: out = clip ? Value(f64(clip->frameCount())) : Value(); break;
        case 13: out = Value(d.name()); break;
        case 14: out = Value(""); break;
        case 15: out = Value(""); break;  // [I] the movie's URL: FIRe's movies have none
        case 16: out = Value(1); break;
        case 17: out = Value(true); break;
        case 18: out = Value(5); break;
        case 19: out = Value("HIGH"); break;
        case 20:
        case 21: {
            // 0xAF79F0 case 0x14 / 0x15: the pointer's position taken into the clip's own space
            // (0xAF90B0: the clips' matrices from the clip up to the root, inverted), in twips
            // truncated to ints, then / 20; 0 before any pointer event
            i32 px = 0, py = 0;
            if (!rt.host().pointer(px, py)) {
                out = Value(arith::made(0.0));
                break;
            }
            Matrix chain = d.matrix();
            for (DisplayObject* o = d.parent(); o && o->parent(); o = o->parent()) chain = o->matrix() * chain;
            f32 lx = f32(px), ly = f32(py);
            if (d.parent()) chain.inverse().apply(f32(px), f32(py), lx, ly);
            out = Value(arith::made(f64(i32(i == 20 ? lx : ly)) / 20.0));
            break;
        }
        case 24: out = d.fireDPSId().empty() ? Value() : Value(d.fireDPSId()); break;
        default: out = Value(); break;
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
                if (std::isinf(n)) n = -INFINITY;
                const Matrix& m = d.matrix();
                f32 target = toTwips(n);
                if (d.kind() == DisplayObject::Kind::TextField) {
                    // the rectangle's corner goes there (0xAFDAE0 case 0 / 1: the translation is the
                    // position less the corner's offset, the matrix's vector transform 0xB032E0)
                    const Rect r = rt.host().layout(static_cast<TextField&>(d)).bounds;
                    const f64 offset = i == 0 ? f64(m.a) * r.xMin + f64(m.c) * r.yMin : f64(m.b) * r.xMin + f64(m.d) * r.yMin;
                    target -= f32(std::llround(offset));
                }
                d.setTranslation(i == 0 ? target : m.tx, i == 1 ? target : m.ty);
                d.markScripted();
            }
            break;
        case 2:
            if (coerceNumber(rt, value, n)) setScaleX(d, n);
            break;
        case 3:
            if (coerceNumber(rt, value, n)) setScaleY(d, n);
            break;
        case 6:  // _alpha: the alpha multiplier in 8.8 (Ruffle's Fixed8::from_f64)
            if (coerceNumber(rt, value, n)) {
                if (std::isinf(n)) n = 0;
                ColorTransform c = d.colorTransform();
                c.mult[3] = i32(std::clamp(n / 100.0 * 256.0, -32768.0, 32767.0));
                d.setColorTransform(c);
                d.markScripted();
            }
            break;
        case 7:  // _visible: a number (Flash 4's), "false" is NaN and changes nothing
            if (coerceNumber(rt, value, n)) d.setVisible(n != 0);
            break;
        case 8:
        case 9:
            if (coerceNumber(rt, value, n)) setSize(rt, d, n, i == 8);
            break;
        case 10:
            if (coerceNumber(rt, value, n)) {
                n = std::fmod(n, 360.0);
                if (n < -180) n += 360;
                else if (n > 180) n -= 360;
                setRotation(d, n);
            }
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

}  // namespace fire::as
