#include "FIRe/ActionScript/Tween/Tweens.h"

namespace LyN::FIRe::ActionScript {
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
