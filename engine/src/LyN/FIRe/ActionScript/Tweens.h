#pragma once

#include <memory>
#include <string>
#include <vector>

#include "FIRe/ActionScript/ActionScriptObject.h"

// FIRe's native display-property tweens: the Tween class that `fire.utils.Tween` / `FireTween` queue (0xB10610) and
// advance each update, and the easing equations they run (Ease.cpp's, the table at 0xD2150C).
// Was: Tweens.h, Tweens.cpp (the Tween class), Ease.cpp (the easing functions).

namespace LyN::FIRe::ActionScript {
class Runtime;
class Tracer;

// The easing equations, in the order of FIRe's table (0xD2150C); `kEaseCount` is also what an unknown name gives
enum TweenEaseIndex : unsigned {
    kEaseNone = 0,
    kEaseRegularIn = 1,
    kEaseRegularOut = 2,
    kEaseRegularInOut = 3,
    kEaseStrongIn = 4,
    kEaseStrongOut = 5,
    kEaseStrongInOut = 6,
    kEaseBackIn = 7,
    kEaseBackOut = 8,
    kEaseBackInOut = 9,
    kEaseBounceIn = 10,
    kEaseBounceOut = 11,
    kEaseBounceInOut = 12,
    kEaseBezier = 13,
    kEaseCount = 14,
};

// FIRe's native display-property tweens (0xC393B0, 0xAC5310).
class Tweens {
public:
    Value construct(Runtime& rt, Value self, Args args);
    void advance(Runtime& rt, float dt);
    void trace(Tracer& tracer);

private:
    struct Tween {
        Value target;
        std::string property;
        std::string completion;
        double begin = 0;
        double change = 0;
        float elapsed = 0;
        float duration = 0;
        float point1 = 0;
        float point2 = 0;
        unsigned ease = kEaseCount;
        bool yoyo = false;
        std::shared_ptr<bool> cancelled;
    };

    std::vector<Tween> pending_;
    std::vector<Tween> active_;
};

double tweenEase(unsigned ease, double time, double begin, double change, double duration, double point1,
                 double point2);
}  // namespace LyN::FIRe::ActionScript
