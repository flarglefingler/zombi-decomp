#pragma once

#include <memory>
#include <string>
#include <vector>

#include "FIRe/ActionScript/ActionScriptObject.h"

namespace LyN::FIRe::ActionScript {
class Runtime;
class Tracer;

// FIRe's native display-property tweens (0xC393B0, 0xAC5310).
class Tweens {
public:
    Value construct(Runtime& rt, Value self, Args args);
    void advance(Runtime& rt, float dt);
    void trace(Tracer& tracer);

private:
    struct Tween {
        Value target;
        std::string property, completion;
        double begin = 0, change = 0;
        float elapsed = 0, duration = 0, point1 = 0, point2 = 0;
        unsigned ease = 14;
        bool yoyo = false;
        std::shared_ptr<bool> cancelled;
    };

    std::vector<Tween> pending_, active_;
};

double tweenEase(unsigned ease, double time, double begin, double change, double duration, double point1,
                 double point2);
}  // namespace LyN::FIRe::ActionScript
