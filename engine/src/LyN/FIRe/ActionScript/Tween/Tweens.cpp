#include "FIRe/ActionScript/Tween/Tweens.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "FIRe/ActionScript/ExtendedEvents.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/DisplayList/DisplayObject.h"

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
}  // namespace LyN::FIRe::ActionScript
