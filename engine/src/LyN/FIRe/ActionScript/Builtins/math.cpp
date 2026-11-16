// Math (ASnative 200; "abs,min,max,sin,cos,atan2,tan,exp,log,sqrt,round,random,floor,ceil,atan,
// asin,acos,pow" and the constants the bootstrap sets). After Ruffle's math.rs (MIT): the first two
// arguments always converted, min / max NaN if either is, round = floor(x + 0.5) with the sum in the x87's registers (0xB32D90).
#include <cmath>

#include "FIRe/ActionScript/Arithmetic.h"
#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

void installMath(Runtime& rt, Object* global) {
    Object* math = rt.makeObject();
    global->define("Math", Value(math), kDontEnum);
    const u8 attrs = kDontEnum | kDontDelete | kReadOnly;
    math->define("E", Value(2.718281828459045), attrs);
    math->define("LN10", Value(2.302585092994046), attrs);
    math->define("LN2", Value(0.6931471805599453), attrs);
    math->define("LOG10E", Value(0.4342944819032518), attrs);
    math->define("LOG2E", Value(1.4426950408889634), attrs);
    math->define("PI", Value(3.141592653589793), attrs);
    math->define("SQRT1_2", Value(0.7071067811865476), attrs);
    math->define("SQRT2", Value(1.4142135623730951), attrs);

    enum Op {
        kAbs,
        kMin,
        kMax,
        kSin,
        kCos,
        kAtan2,
        kTan,
        kExp,
        kLog,
        kSqrt,
        kRound,
        kRandom,
        kFloor,
        kCeil,
        kAtan,
        kAsin,
        kAcos,
        kPow
    };
    static constexpr const char* kNames[] = {"abs",   "min",  "max",  "sin",  "cos",   "atan2",
                                             "tan",   "exp",  "log",  "sqrt", "round", "random",
                                             "floor", "ceil", "atan", "asin", "acos",  "pow"};

    for (int op = kAbs; op <= kPow; op++) {
        rt.defineMethod(
            math, kNames[op],
            [op](Runtime& rt, const Value&, Args args) -> Value {
                const f64 x = rt.toNumber(arg(args, 0)), y = rt.toNumber(arg(args, 1));
                switch (op) {
                    case kAbs:
                        return Value(std::fabs(x));
                    case kMin:
                        if (args.empty()) return Value(f64(INFINITY));
                        if (std::isnan(x) || std::isnan(y)) return Value(f64(NAN));
                        return Value(x < y ? x : y);  // 0xB2DE10 case 1: the first when it is less, else the second
                    case kMax:
                        if (args.empty()) return Value(f64(-INFINITY));
                        if (std::isnan(x) || std::isnan(y)) return Value(f64(NAN));
                        return Value(y < x ? x : y);  // case 2: the first when the second is less, else the second
                    case kSin:
                        return Value(std::sin(x));
                    case kCos:
                        return Value(std::cos(x));
                    case kAtan2:
                        return Value(std::atan2(x, y));
                    case kTan:
                        return Value(std::tan(x));
                    case kExp:
                        return Value(std::exp(x));
                    case kLog:
                        return Value(std::log(x));
                    case kSqrt:
                        return Value(std::sqrt(x));

                    // 0xB32D90: x + 0.5 in the registers
                    case kRound:
                        return Value(arith::made(std::floor(arith::add(x, 0.5))));
                    case kRandom:
                        return Value(f64(rt.random()) / 2147483648.0);
                    case kFloor:
                        return Value(std::floor(x));
                    case kCeil:
                        return Value(std::ceil(x));
                    case kAtan:
                        return Value(std::atan(x));
                    case kAsin:
                        return Value(std::asin(x));
                    case kAcos:
                        return Value(std::acos(x));
                    case kPow:
                        return Value(std::pow(x, y));
                }

                return Value(f64(NAN));
            },
            attrs);
    }
}

}  // namespace LyN::FIRe::ActionScript
