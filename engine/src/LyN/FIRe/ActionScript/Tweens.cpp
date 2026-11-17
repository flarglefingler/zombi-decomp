#include "FIRe/ActionScript/Tweens.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/DisplayList/DisplayObject.h"

// Tweens (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Tweens.cpp                        (no class of its own)
//   Ease.cpp                          (no class of its own)

namespace LyN::FIRe::ActionScript {

namespace {
const char* properties[] = {"_x",     "_y",     "_xscale", "_yscale", "_alpha", "_width", "_height", "_rotation",
                            "_multA", "_multR", "_multG",  "_multB",  "_addA",  "_addR",  "_addG",   "_addB"};
const char* eases[] = {"EaseNone",      "EaseRegularIn",   "EaseRegularOut",  "EaseRegularInOut", "EaseStrongIn",
                       "EaseStrongOut", "EaseStrongInOut", "EaseBackIn",      "EaseBackOut",      "EaseBackInOut",
                       "EaseBounceIn",  "EaseBounceOut",   "EaseBounceInOut", "EaseBezier"};

// 0xB105E0: releasing a retained looping AS tween cancels its native record (0xAC5130).
class TweenHandle final : public Object {
public:
    TweenHandle(Value proto, std::shared_ptr<bool> cancelled) : Object(proto), cancelled_(std::move(cancelled)) {}
    ~TweenHandle() override { *cancelled_ = true; }

private:
    std::shared_ptr<bool> cancelled_;
};

void propertySet(Runtime& rt, Object& target, const std::string& property, double value) {
    if (property.starts_with("_mult") || property.starts_with("_add")) {
        if (target.cls() != Object::Class::Stage) return;
        DisplayObject* display = static_cast<StageObject&>(target).display();
        if (!display) return;

        // 0xAC4790 -> 0xACD020..0xACCF00: native colour components are multipliers/additions,
        // unlike ActionScript Color's percentage-based transform.
        const std::string channels = "ARGB";
        const size_t component = channels.find(property.back());
        if (component == std::string::npos) return;
        const unsigned channel = (unsigned(component) + 3) % 4;
        auto color = display->colorTransform();
        if (property.starts_with("_mult"))
            color.mult[channel] = i32(value * 256);
        else
            color.add[channel] = i32(value);
        display->setColorTransform(color);
        display->markScripted();
    } else {
        // Native scale values are unit ratios; the AS display properties use percent (0xACD230).
        if (property == "_alpha") value = std::clamp(value, 0.0, 1.0);  // 0xACCE40
        if (property == "_xscale" || property == "_yscale" || property == "_alpha") value *= 100;
        target.set(rt, property, Value(value));
    }
}
}  // namespace

Value Tweens::construct(Runtime& rt, Value self, Args args) {
    // 0xB10610: target, property, easing, begin, finish, duration, point1, point2, yoyo, [completion event].
    if (args.size() < 9 || !args[0].isObject() || !args[1].isString() || !args[2].isString() || !args[8].isBoolean())
        return self;
    Object* object = args[0].object();
    if (object->cls() != Object::Class::Stage || !static_cast<StageObject*>(object)->display()) return self;
    for (unsigned i = 3; i < 8; ++i)
        if (!std::isfinite(rt.toNumber(args[i]))) return self;  // 0xB10410
    if (args.size() > 9 && !args[9].isString()) return self;

    Tween tween;
    tween.target = args[0];
    tween.property = args[1].string();
    if (std::find(properties, properties + 16, tween.property) == properties + 16) return self;
    const auto ease = std::find(eases, eases + 14, args[2].string());
    tween.ease = unsigned(ease - eases);
    tween.begin = rt.toNumber(args[3]);
    tween.change = rt.toNumber(args[4]) - tween.begin;
    tween.duration = float(rt.toNumber(args[5]));
    tween.point1 = float(rt.toNumber(args[6]));
    tween.point2 = float(rt.toNumber(args[7]));
    tween.yoyo = rt.toBoolean(args[8]);
    if (args.size() > 9) tween.completion = args[9].string();
    if (tween.yoyo) {
        tween.cancelled = std::make_shared<bool>(false);
        self = Value(rt.heap().make<TweenHandle>(self.object()->proto(), tween.cancelled));
    }

    // 0xAC3A60 / 0xC393B0: queued, not applied by the constructor.
    pending_.push_back(std::move(tween));

    // 0xB10610 adds these methods to a successfully constructed instance.
    rt.defineMethod(self.object(), "toString",
                    [](Runtime&, const Value&, Args) -> Value { return Value("[object FireTween]"); });
    rt.defineMethod(self.object(), "valueOf", [](Runtime&, const Value& value, Args) -> Value { return value; });

    return self;
}

void Tweens::advance(Runtime& rt, float dt) {
    if (dt == 0) return;  // 0xAC5310

    // Pending tweens replace any active tween on the same object/property (0xAC5010).
    auto pending = std::move(pending_);
    pending_.clear();
    for (Tween& tween : pending) {
        if (tween.cancelled && *tween.cancelled) continue;
        std::erase_if(active_, [&](const Tween& old) {
            return old.target.object() == tween.target.object() && old.property == tween.property;
        });

        active_.push_back(std::move(tween));
    }

    // Completion events can construct more tweens. Keep those pending until the next update.
    for (size_t i = 0; i < active_.size();) {
        Tween& tween = active_[i];
        Object* target = tween.target.object();
        const bool gone = !target || !static_cast<StageObject*>(target)->display();

        if (gone || (tween.cancelled && *tween.cancelled)) {
            active_.erase(active_.begin() + i);
            continue;
        }

        tween.elapsed += dt;
        bool finished = tween.elapsed > tween.duration;  // strict, 0xAC4A20
        if (finished) {
            // 0xAC4660: event before the terminal write; yoyo repeats, reversing the endpoints.
            const std::string event = tween.completion;
            if (!tween.yoyo)
                tween.elapsed = tween.duration;
            else {
                tween.begin += tween.change;
                tween.change = -tween.change;
                tween.elapsed = 0;
            }

            if (!event.empty()) rt.extendedEvents().dispatch(rt, event, {});
        }

        propertySet(rt, *target, tween.property,
                    tweenEase(tween.ease, tween.elapsed, tween.begin, tween.change, tween.duration, tween.point1,
                              tween.point2));
        if (finished && !tween.yoyo)
            active_.erase(active_.begin() + i);
        else
            ++i;
    }
}

void Tweens::trace(Tracer& tracer) {
    for (const Tween& tween : pending_) tracer.mark(tween.target);
    for (const Tween& tween : active_) tracer.mark(tween.target);
}

namespace {
double bounce(double x) {  // 0xACC6C0
    if (x < 1.0 / 2.75) return 7.5625 * x * x;
    if (x < 2.0 / 2.75) {
        x -= 1.5 / 2.75;
        return 7.5625 * x * x + 0.75;
    }

    if (x < 2.5 / 2.75) {
        x -= 2.25 / 2.75;
        return 7.5625 * x * x + 0.9375;
    }

    x -= 2.625 / 2.75;
    return 7.5625 * x * x + 0.984375;
}
}  // namespace

double tweenEase(unsigned ease, double time, double begin, double change, double duration, double point1,
                 double point2) {
    // 0xAC3FF0 dispatches the table 0xD2150C to these fourteen equations.
    double x = time / duration;
    double y = 0;

    switch (ease) {
        case 0:
            y = x;
            break;  // 0xACC770
        case 1:
            y = x * x;
            break;  // 0xACC790
        case 2:
            y = -x * (x - 2);
            break;  // 0xACC800
        case 3:  // 0xACC7B0
            x *= 2;
            y = x < 1 ? 0.5 * x * x : -0.5 * ((x - 1) * (x - 3) - 1);
            break;
        case 4:
            y = x * x * x * x * x;
            break;  // 0xACC820
        case 5:
            x -= 1;
            y = 1 + x * x * x * x * x;
            break;  // 0xACC890
        case 6:  // 0xACC840
            x *= 2;
            if (x < 1)
                y = 0.5 * x * x * x * x * x;
            else {
                x -= 2;
                y = 0.5 * (2 + x * x * x * x * x);
            }

            break;
        case 7:
            y = x * x * (2.70158 * x - 1.70158);
            break;  // 0xACC500
        case 8:
            x -= 1;
            y = 1 + x * x * (2.70158 * x + 1.70158);
            break;  // 0xACC5A0
        case 9:  // 0xACC530
            x *= 2;
            if (x < 1)
                y = 0.5 * x * x * (3.5949095 * x - 2.5949095);
            else {
                x -= 2;
                y = 0.5 * (2 + x * x * (3.5949095 * x + 2.5949095));
            }

            break;
        case 10:
            y = 1 - bounce(1 - x);
            break;  // 0xACC610
        case 11:
            y = bounce(x);
            break;
        case 12:
            y = x < 0.5 ? 0.5 * (1 - bounce(1 - 2 * x)) : 0.5 * (1 + bounce(2 * x - 1));
            break;
        case 13:  // 0xACC5D0: cubic Bezier's controls are absolute property values.
            return begin + (x * x * change + (1 - x) * 3 * ((point2 - begin) * x + (point1 - begin) * (1 - x))) * x;
        default:
            return 0;
    }

    return begin + change * y;
}

}  // namespace LyN::FIRe::ActionScript
