#include <cmath>

#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionQueue.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

// The functions and the Math class that live directly on _global (docs/formats/fire.md 8.5):
//   global functions  parseInt, parseFloat, isNaN, isFinite, escape, unescape, trace, ASSetPropFlags, the timers
//                     (setInterval, setTimeout and their clear functions), and NaN and Infinity
//   Math              the Flash 8 functions and constants (ASnative 200)
// Was: global_functions.cpp / math.cpp
// Each part keeps its own comments, addresses and markers.

namespace LyN::FIRe::ActionScript {

// The global functions (the bootstrap's __nameTable: escape, unescape, parseInt, parseFloat
// ASnative 100, 0-3; trace 100, 4; isNaN, isFinite 200, 18-19; setInterval, clearInterval,
// setTimeout, clearTimeout 250, 0-3; ASSetPropFlags 1, 0), NaN and Infinity (0xAF9170).
namespace {

// escape: the two hex digits of a byte are its high and its low nibble
constexpr u32 kNibbleBits = 4;
constexpr u32 kLowNibbleMask = 0xF;  // 15

// unescape: "%XX" has two hex digits, which are read in base 16 into a value that must stay below 0x100
constexpr int kEscapeHexDigitCount = 2;
constexpr u32 kHexBase = 16;
constexpr u32 kByteLimit = 0x100;
constexpr int kLetterDigitValueStart = 10;  // 'a' is the digit value 10
constexpr int kAsciiLowerCaseBit = 0x20;    // ORed in to read 'A'-'F' as 'a'-'f'

// ASSetPropFlags: only the three attribute bits (DontEnum 1, DontDelete 2, ReadOnly 4) are kept
constexpr u32 kPropertyFlagsMask = 7;
constexpr char kPropertyNameSeparator = ',';

// escape (ASnative 100, 0): every byte of the UTF-8 but [0-9A-Za-z] as %XX (Ruffle's escape_internal)
std::string escape(const std::string& text) {
    static const char* hexDigits = "0123456789ABCDEF";
    std::string out;

    for (char character : text) {
        const u8 byte = u8(character);

        if ((byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z')) {
            out.push_back(char(byte));
        } else {
            out.push_back('%');
            out.push_back(hexDigits[byte >> kNibbleBits]);
            out.push_back(hexDigits[byte & kLowNibbleMask]);
        }
    }

    return out;
}

// unescape (ASnative 100, 1), Flash's as Ruffle has it (MIT): %XX a byte; a '%' drops what
// follows it up to two hex digits, and the first other character after it; '+' a space; the
// bytes then read as UTF-8
std::string unescape(const std::string& text) {
    std::string out;
    int remain = 0;
    std::string hexDigits;

    for (char character : text) {
        if (character == '%') {
            remain = kEscapeHexDigitCount;  // (the digits so far kept: "%4%41" makes 0x441, not a byte, dropped)
        } else if (remain > 0 && std::isxdigit(u8(character))) {
            hexDigits.push_back(character);

            if (--remain == 0) {
                u32 byteValue = 0;

                for (char hexDigit : hexDigits) {
                    const u32 digitValue = u32(std::isdigit(u8(hexDigit))
                                                   ? hexDigit - '0'
                                                   : (hexDigit | kAsciiLowerCaseBit) - 'a' + kLetterDigitValueStart);

                    byteValue = std::min<u32>(byteValue * kHexBase + digitValue, kByteLimit);
                }

                if (byteValue < kByteLimit) out.push_back(char(byteValue));
                hexDigits.clear();
            }
        } else if (remain > 0) {
            remain = 0;
            hexDigits.clear();
        } else {
            out.push_back(character == '+' ? ' ' : character);
        }
    }

    return toUtf8(toUtf16(out));
}

void setFlags(Property& property, u32 setBits, u32 clearBits) {
    property.attributes = u8(((property.attributes & ~clearBits) | setBits) & kPropertyFlagsMask);
}

Value addTimer(Runtime& runtime, Args args, bool once) {
    // setInterval(function, ms, args...) or setInterval(object, "method", ms, args...)
    if (!arg(args, 0).isObject()) return Value();

    Object* firstArgument = args[0].object();
    Value callback;
    Value target;
    std::string method;
    size_t at;

    if (firstArgument->isFunction()) {
        callback = args[0];
        at = 1;
    } else {
        target = args[0];
        method = runtime.toString(arg(args, 1));
        at = 2;
    }

    if (arg(args, at).isUndefined()) return Value();

    const i32 ms = runtime.toInt32(args[at]);
    std::vector<Value> extra(args.begin() + std::min(args.size(), at + 1), args.end());

    // [I] setTimeout's single shot isn't separate: no movie uses it
    (void)once;

    return Value(runtime.intervals().add(callback, target, method, u32(std::max(ms, 1)), std::move(extra),
                                         runtime.host().timer()));
}

}  // namespace

void installGlobalFunctions(Runtime& runtime, Object* global) {
    global->define("NaN", Value(f64(NAN)), kDontEnum);
    global->define("Infinity", Value(f64(INFINITY)), kDontEnum);

    runtime.defineMethod(global, "parseInt", [](Runtime& runtime, const Value&, Args args) -> Value {
        if (args.empty()) return Value();

        const bool radixGiven = args.size() > 1;

        return Value(parseIntString(runtime.toString(args[0]), radixGiven ? runtime.toInt32(args[1]) : 0, radixGiven));
    });

    runtime.defineMethod(global, "parseFloat", [](Runtime& runtime, const Value&, Args args) -> Value {
        if (args.empty()) return Value();

        return Value(parseFloatPrefix(runtime.toString(args[0])));
    });

    runtime.defineMethod(global, "isNaN", [](Runtime& runtime, const Value&, Args args) -> Value {
        return Value(args.empty() || std::isnan(runtime.toNumber(args[0])));
    });

    runtime.defineMethod(global, "isFinite", [](Runtime& runtime, const Value&, Args args) -> Value {
        return Value(!args.empty() && std::isfinite(runtime.toNumber(args[0])));
    });

    runtime.defineMethod(global, "escape", [](Runtime& runtime, const Value&, Args args) -> Value {
        return args.empty() ? Value() : Value(escape(runtime.toString(args[0])));
    });

    runtime.defineMethod(global, "unescape", [](Runtime& runtime, const Value&, Args args) -> Value {
        return args.empty() ? Value() : Value(unescape(runtime.toString(args[0])));
    });

    // trace() called as a function (ASnative 100, 4) [I: like the Trace action, nothing printed]
    runtime.defineMethod(global, "trace", [](Runtime& runtime, const Value&, Args args) -> Value {
        if (runtime.traceLevel() >= 1 && !args.empty())
            runtime.traceOutput(args[0].isString() ? args[0].string() : "(trace)");

        return Value();
    });

    // ASSetPropFlags(object, names (comma-separated) or null for all, set, clear)
    runtime.defineMethod(global, "ASSetPropFlags", [](Runtime& runtime, const Value&, Args args) -> Value {
        Object* object = arg(args, 0).object();
        if (!object || args.size() < 2) return Value();

        const u32 setBits = u32(runtime.toInt32(arg(args, 2)));
        const u32 clearBits = u32(runtime.toInt32(arg(args, 3)));

        if (args[1].isNull()) {
            for (auto& [name, property] : object->properties().entries()) setFlags(property, setBits, clearBits);
        } else {
            const std::string names = runtime.toString(args[1]);
            size_t start = 0;

            while (start <= names.size()) {
                size_t end = names.find(kPropertyNameSeparator, start);
                if (end == std::string::npos) end = names.size();

                if (Property* property = object->properties().find(names.substr(start, end - start)))
                    setFlags(*property, setBits, clearBits);

                start = end + 1;
            }
        }

        return Value();
    });

    runtime.defineMethod(global, "setInterval", [](Runtime& runtime, const Value&, Args args) -> Value {
        return addTimer(runtime, args, false);
    });

    runtime.defineMethod(global, "setTimeout", [](Runtime& runtime, const Value&, Args args) -> Value {
        return addTimer(runtime, args, true);
    });

    auto clearTimer = [](Runtime& runtime, const Value&, Args args) -> Value {
        if (args.empty()) return Value();

        return Value(runtime.intervals().remove(u32(runtime.toInt32(args[0]))));
    };
    runtime.defineMethod(global, "clearInterval", clearTimer);
    runtime.defineMethod(global, "clearTimeout", clearTimer);
}

// Math (ASnative 200; "abs,min,max,sin,cos,atan2,tan,exp,log,sqrt,round,random,floor,ceil,atan,
// asin,acos,pow" and the constants the bootstrap sets). After Ruffle's math.rs (MIT): the first two
// arguments always converted, min / max NaN if either is, round = floor(x + 0.5) with the sum in the x87's registers (0xB32D90).
namespace {

// The constants the bootstrap sets on Math
constexpr f64 kMathE = 2.718281828459045;
constexpr f64 kMathLn10 = 2.302585092994046;
constexpr f64 kMathLn2 = 0.6931471805599453;
constexpr f64 kMathLog10E = 0.4342944819032518;
constexpr f64 kMathLog2E = 1.4426950408889634;
constexpr f64 kMathPi = 3.141592653589793;
constexpr f64 kMathSqrt1Over2 = 0.7071067811865476;
constexpr f64 kMathSqrt2 = 1.4142135623730951;

constexpr f64 kRandomRange = 2147483648.0;  // 2^31: Runtime::random() makes 31 bits, Math.random() is below 1

}  // namespace

void installMath(Runtime& runtime, Object* global) {
    Object* math = runtime.makeObject();
    global->define("Math", Value(math), kDontEnum);

    const u8 attributes = kDontEnum | kDontDelete | kReadOnly;
    math->define("E", Value(kMathE), attributes);
    math->define("LN10", Value(kMathLn10), attributes);
    math->define("LN2", Value(kMathLn2), attributes);
    math->define("LOG10E", Value(kMathLog10E), attributes);
    math->define("LOG2E", Value(kMathLog2E), attributes);
    math->define("PI", Value(kMathPi), attributes);
    math->define("SQRT1_2", Value(kMathSqrt1Over2), attributes);
    math->define("SQRT2", Value(kMathSqrt2), attributes);

    // The functions in the order of the bootstrap's list (the names just below)
    enum MathFunction {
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

    static constexpr const char* kFunctionNames[] = {"abs",   "min",  "max",  "sin",  "cos",   "atan2",
                                                     "tan",   "exp",  "log",  "sqrt", "round", "random",
                                                     "floor", "ceil", "atan", "asin", "acos",  "pow"};

    for (int function = kAbs; function <= kPow; function++) {
        runtime.defineMethod(
            math, kFunctionNames[function],
            [function](Runtime& runtime, const Value&, Args args) -> Value {
                const f64 first = runtime.toNumber(arg(args, 0));
                const f64 second = runtime.toNumber(arg(args, 1));

                switch (function) {
                    case kAbs:
                        return Value(std::fabs(first));
                    case kMin:
                        if (args.empty()) return Value(f64(INFINITY));
                        if (std::isnan(first) || std::isnan(second)) return Value(f64(NAN));

                        // 0xB2DE10 case 1: the first when it is less, else the second
                        return Value(first < second ? first : second);
                    case kMax:
                        if (args.empty()) return Value(f64(-INFINITY));
                        if (std::isnan(first) || std::isnan(second)) return Value(f64(NAN));

                        // case 2: the first when the second is less, else the second
                        return Value(second < first ? first : second);
                    case kSin:
                        return Value(std::sin(first));
                    case kCos:
                        return Value(std::cos(first));
                    case kAtan2:
                        return Value(std::atan2(first, second));
                    case kTan:
                        return Value(std::tan(first));
                    case kExp:
                        return Value(std::exp(first));
                    case kLog:
                        return Value(std::log(first));
                    case kSqrt:
                        return Value(std::sqrt(first));

                    // 0xB32D90: x + 0.5 in the registers
                    case kRound:
                        return Value(arith::made(std::floor(arith::add(first, 0.5))));
                    case kRandom:
                        return Value(f64(runtime.random()) / kRandomRange);
                    case kFloor:
                        return Value(std::floor(first));
                    case kCeil:
                        return Value(std::ceil(first));
                    case kAtan:
                        return Value(std::atan(first));
                    case kAsin:
                        return Value(std::asin(first));
                    case kAcos:
                        return Value(std::acos(first));
                    case kPow:
                        return Value(std::pow(first, second));
                }

                return Value(f64(NAN));
            },
            attributes);
    }
}

}  // namespace LyN::FIRe::ActionScript
