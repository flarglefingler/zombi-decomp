#include "FIRe/ActionScript/Tweens.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/DisplayList/DisplayObject.h"

// FIRe's native display-property tweens (0xC393B0, 0xAC5310):
//   Tweens      the constructor of `fire.utils.Tween` / `FireTween` (0xB10610), which queues a tween, and the
//               per-update advance that runs the active ones and writes the property each step
//   tweenEase   the fourteen easing equations the tweens run (0xAC3FF0, the table 0xD2150C)
// Was: Tweens.cpp / Tweens.h (the Tween class), Ease.cpp (the easing functions).

namespace LyN::FIRe::ActionScript {

namespace {

// The properties a native tween may drive, and the names of its easing equations (in kEaseNone... order)
constexpr const char* kTweenProperties[] = {"_x",      "_y",        "_xscale", "_yscale", "_alpha", "_width",
                                            "_height", "_rotation", "_multA",  "_multR",  "_multG", "_multB",
                                            "_addA",   "_addR",     "_addG",   "_addB"};
constexpr const char* kEaseNames[] = {"EaseNone",        "EaseRegularIn", "EaseRegularOut",  "EaseRegularInOut",
                                      "EaseStrongIn",    "EaseStrongOut", "EaseStrongInOut", "EaseBackIn",
                                      "EaseBackOut",     "EaseBackInOut", "EaseBounceIn",    "EaseBounceOut",
                                      "EaseBounceInOut", "EaseBezier"};
static_assert(std::size(kEaseNames) == kEaseCount);

// The constructor's arguments (0xB10610): target, property, easing, begin, finish, duration, point1, point2, yoyo,
// [completion event]
enum ConstructArgument : unsigned {
    kArgTarget = 0,
    kArgProperty = 1,
    kArgEase = 2,
    kArgBegin = 3,
    kArgFinish = 4,
    kArgDuration = 5,
    kArgPoint1 = 6,
    kArgPoint2 = 7,
    kArgYoyo = 8,
    kArgCompletion = 9,
};

// Everything up to the yoyo flag must be there; the completion event is optional
constexpr size_t kRequiredArgumentCount = 9;

// The native colour components are multipliers (8.8: 256 is 1.0) and additions of the display object's colour
// transform, indexed red, green, blue, alpha; the property names end in the letters of "ARGB"
constexpr double kColorMultiplierOne = 256;
constexpr unsigned kColorChannelCount = 4;
constexpr unsigned kArgbToRgbaShift = 3;  // (index in "ARGB" + 3) % 4 is the index in the transform: A 3, R 0, G 1, B 2

// The tweens' scale and alpha values are unit ratios; the script's display properties are percents
constexpr double kPercentPerUnit = 100;

// The bounce equation (Penner's, 0xACC6C0): its four parabolas share the divisor 2.75 and scale 7.5625
constexpr double kBounceDivisor = 2.75;
constexpr double kBounceScale = 7.5625;
constexpr double kBounceSecondOffset = 0.75;
constexpr double kBounceThirdOffset = 0.9375;
constexpr double kBounceLastOffset = 0.984375;

// The back equations' overshoot (Penner's 1.70158, and its other forms in the in-out equation)
constexpr double kBackOvershootPlusOne = 2.70158;
constexpr double kBackOvershoot = 1.70158;
constexpr double kBackInOutSlope = 3.5949095;
constexpr double kBackInOutOffset = 2.5949095;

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

        const unsigned channel = (unsigned(component) + kArgbToRgbaShift) % kColorChannelCount;
        auto color = display->colorTransform();
        if (property.starts_with("_mult"))
            color.mult[channel] = i32(value * kColorMultiplierOne);
        else
            color.add[channel] = i32(value);

        display->setColorTransform(color);
        display->markScripted();
    } else {
        // Native scale values are unit ratios; the AS display properties use percent (0xACD230).
        if (property == "_alpha") value = std::clamp(value, 0.0, 1.0);  // 0xACCE40
        if (property == "_xscale" || property == "_yscale" || property == "_alpha") value *= kPercentPerUnit;

        target.set(rt, property, Value(value));
    }
}
}  // namespace

Value Tweens::construct(Runtime& rt, Value self, Args args) {
    // 0xB10610: target, property, easing, begin, finish, duration, point1, point2, yoyo, [completion event].
    if (args.size() < kRequiredArgumentCount || !args[kArgTarget].isObject() || !args[kArgProperty].isString() ||
        !args[kArgEase].isString() || !args[kArgYoyo].isBoolean())
        return self;

    Object* object = args[kArgTarget].object();
    if (object->cls() != Object::Class::Stage || !static_cast<StageObject*>(object)->display()) return self;

    for (unsigned i = kArgBegin; i < kArgYoyo; ++i)
        if (!std::isfinite(rt.toNumber(args[i]))) return self;  // 0xB10410

    if (args.size() > kArgCompletion && !args[kArgCompletion].isString()) return self;

    Tween tween;
    tween.target = args[kArgTarget];
    tween.property = args[kArgProperty].string();
    if (std::find(std::begin(kTweenProperties), std::end(kTweenProperties), tween.property) ==
        std::end(kTweenProperties))
        return self;

    const auto easeEntry = std::find(std::begin(kEaseNames), std::end(kEaseNames), args[kArgEase].string());
    tween.ease = unsigned(easeEntry - kEaseNames);
    tween.begin = rt.toNumber(args[kArgBegin]);
    tween.change = rt.toNumber(args[kArgFinish]) - tween.begin;
    tween.duration = float(rt.toNumber(args[kArgDuration]));
    tween.point1 = float(rt.toNumber(args[kArgPoint1]));
    tween.point2 = float(rt.toNumber(args[kArgPoint2]));
    tween.yoyo = rt.toBoolean(args[kArgYoyo]);
    if (args.size() > kArgCompletion) tween.completion = args[kArgCompletion].string();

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
            if (!tween.yoyo) {
                tween.elapsed = tween.duration;
            } else {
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
    if (x < 1.0 / kBounceDivisor) return kBounceScale * x * x;

    if (x < 2.0 / kBounceDivisor) {
        x -= 1.5 / kBounceDivisor;
        return kBounceScale * x * x + kBounceSecondOffset;
    }

    if (x < 2.5 / kBounceDivisor) {
        x -= 2.25 / kBounceDivisor;
        return kBounceScale * x * x + kBounceThirdOffset;
    }

    x -= 2.625 / kBounceDivisor;
    return kBounceScale * x * x + kBounceLastOffset;
}
}  // namespace

double tweenEase(unsigned ease, double time, double begin, double change, double duration, double point1,
                 double point2) {
    // 0xAC3FF0 dispatches the table 0xD2150C to these fourteen equations.
    double x = time / duration;
    double y = 0;

    switch (ease) {
        case kEaseNone:  // 0xACC770
            y = x;
            break;
        case kEaseRegularIn:  // 0xACC790
            y = x * x;
            break;
        case kEaseRegularOut:  // 0xACC800
            y = -x * (x - 2);
            break;
        case kEaseRegularInOut:  // 0xACC7B0
            x *= 2;
            y = x < 1 ? 0.5 * x * x : -0.5 * ((x - 1) * (x - 3) - 1);
            break;
        case kEaseStrongIn:  // 0xACC820
            y = x * x * x * x * x;
            break;
        case kEaseStrongOut:  // 0xACC890
            x -= 1;
            y = 1 + x * x * x * x * x;
            break;
        case kEaseStrongInOut:  // 0xACC840
            x *= 2;
            if (x < 1) {
                y = 0.5 * x * x * x * x * x;
            } else {
                x -= 2;
                y = 0.5 * (2 + x * x * x * x * x);
            }

            break;
        case kEaseBackIn:  // 0xACC500
            y = x * x * (kBackOvershootPlusOne * x - kBackOvershoot);
            break;
        case kEaseBackOut:  // 0xACC5A0
            x -= 1;
            y = 1 + x * x * (kBackOvershootPlusOne * x + kBackOvershoot);
            break;
        case kEaseBackInOut:  // 0xACC530
            x *= 2;
            if (x < 1) {
                y = 0.5 * x * x * (kBackInOutSlope * x - kBackInOutOffset);
            } else {
                x -= 2;
                y = 0.5 * (2 + x * x * (kBackInOutSlope * x + kBackInOutOffset));
            }

            break;
        case kEaseBounceIn:  // 0xACC610
            y = 1 - bounce(1 - x);
            break;
        case kEaseBounceOut:
            y = bounce(x);
            break;
        case kEaseBounceInOut:
            y = x < 0.5 ? 0.5 * (1 - bounce(1 - 2 * x)) : 0.5 * (1 + bounce(2 * x - 1));
            break;
        case kEaseBezier:  // 0xACC5D0: cubic Bezier's controls are absolute property values.
            return begin + (x * x * change + (1 - x) * 3 * ((point2 - begin) * x + (point1 - begin) * (1 - x))) * x;
        default:
            return 0;
    }

    return begin + change * y;
}

}  // namespace LyN::FIRe::ActionScript
