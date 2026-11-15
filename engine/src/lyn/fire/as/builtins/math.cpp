// Math (ASnative 200; "abs,min,max,sin,cos,atan2,tan,exp,log,sqrt,round,random,floor,ceil,atan,
// asin,acos,pow" and the constants the bootstrap sets). After Ruffle's math.rs (MIT): the first two
// arguments always converted, min / max NaN if either is, round = floor(x + 0.5) with the sum in the x87's registers (0xB32D90).
#include <cmath>

#include "fire/as/arithmetic.h"
#include "fire/as/builtins/builtins.h"
#include "fire/as/function.h"
#include "fire/as/runtime.h"

namespace fire::as {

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

    enum Op { Abs, Min, Max, Sin, Cos, Atan2, Tan, Exp, Log, Sqrt, Round, Random, Floor, Ceil, Atan, Asin, Acos, Pow };
    static constexpr const char* kNames[] = {"abs",   "min",  "max",  "sin",  "cos",   "atan2",
                                             "tan",   "exp",  "log",  "sqrt", "round", "random",
                                             "floor", "ceil", "atan", "asin", "acos",  "pow"};

    for (int op = Abs; op <= Pow; op++) {
        rt.defineMethod(
            math, kNames[op],
            [op](Runtime& rt, const Value&, Args args) -> Value {
                const f64 x = rt.toNumber(arg(args, 0)), y = rt.toNumber(arg(args, 1));
                switch (op) {
                    case Abs:
                        return Value(std::fabs(x));
                    case Min:
                        if (args.empty()) return Value(f64(INFINITY));
                        if (std::isnan(x) || std::isnan(y)) return Value(f64(NAN));
                        return Value(x < y ? x : y);  // 0xB2DE10 case 1: the first when it is less, else the second
                    case Max:
                        if (args.empty()) return Value(f64(-INFINITY));
                        if (std::isnan(x) || std::isnan(y)) return Value(f64(NAN));
                        return Value(y < x ? x : y);  // case 2: the first when the second is less, else the second
                    case Sin:
                        return Value(std::sin(x));
                    case Cos:
                        return Value(std::cos(x));
                    case Atan2:
                        return Value(std::atan2(x, y));
                    case Tan:
                        return Value(std::tan(x));
                    case Exp:
                        return Value(std::exp(x));
                    case Log:
                        return Value(std::log(x));
                    case Sqrt:
                        return Value(std::sqrt(x));

                    // 0xB32D90: x + 0.5 in the registers
                    case Round:
                        return Value(arith::made(std::floor(arith::add(x, 0.5))));
                    case Random:
                        return Value(f64(rt.random()) / 2147483648.0);
                    case Floor:
                        return Value(std::floor(x));
                    case Ceil:
                        return Value(std::ceil(x));
                    case Atan:
                        return Value(std::atan(x));
                    case Asin:
                        return Value(std::asin(x));
                    case Acos:
                        return Value(std::acos(x));
                    case Pow:
                        return Value(std::pow(x, y));
                }

                return Value(f64(NAN));
            },
            attrs);
    }
}

}  // namespace fire::as
