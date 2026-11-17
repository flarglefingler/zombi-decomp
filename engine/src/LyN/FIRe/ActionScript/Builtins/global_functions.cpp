// The global functions (the bootstrap's __nameTable: escape, unescape, parseInt, parseFloat
// ASnative 100, 0-3; trace 100, 4; isNaN, isFinite 200, 18-19; setInterval, clearInterval,
// setTimeout, clearTimeout 250, 0-3; ASSetPropFlags 1, 0), NaN and Infinity (0xAF9170).
#include <cmath>

#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Conversions.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionQueue.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

namespace {

// escape (ASnative 100, 0): every byte of the UTF-8 but [0-9A-Za-z] as %XX (Ruffle's escape_internal)
std::string escape(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (char ch : s) {
        const u8 c = u8(ch);
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
            out.push_back(char(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }

    return out;
}

// unescape (ASnative 100, 1), Flash's as Ruffle has it (MIT): %XX a byte; a '%' drops what
// follows it up to two hex digits, and the first other character after it; '+' a space; the
// bytes then read as UTF-8
std::string unescape(const std::string& s) {
    std::string out;
    int remain = 0;
    std::string hex;

    for (char c : s) {
        if (c == '%') {
            remain = 2;  // (the digits so far kept: "%4%41" makes 0x441, not a byte, dropped)
        } else if (remain > 0 && std::isxdigit(u8(c))) {
            hex.push_back(c);
            if (--remain == 0) {
                u32 v = 0;
                for (char h : hex)
                    v = std::min<u32>(v * 16 + u32(std::isdigit(u8(h)) ? h - '0' : (h | 0x20) - 'a' + 10), 0x100);
                if (v < 0x100) out.push_back(char(v));
                hex.clear();
            }
        } else if (remain > 0) {
            remain = 0;
            hex.clear();
        } else {
            out.push_back(c == '+' ? ' ' : c);
        }
    }

    return toUtf8(toUtf16(out));
}

void setFlags(Property& p, u32 set, u32 clear) { p.attributes = u8(((p.attributes & ~clear) | set) & 7); }

Value addTimer(Runtime& rt, Args args, bool once) {
    // setInterval(function, ms, args...) or setInterval(object, "method", ms, args...)
    if (!arg(args, 0).isObject()) return Value();
    Object* o = args[0].object();
    Value fn, target;
    std::string method;
    size_t at;

    if (o->isFunction()) {
        fn = args[0];
        at = 1;
    } else {
        target = args[0];
        method = rt.toString(arg(args, 1));
        at = 2;
    }

    if (arg(args, at).isUndefined()) return Value();
    const i32 ms = rt.toInt32(args[at]);
    std::vector<Value> extra(args.begin() + std::min(args.size(), at + 1), args.end());

    // [I] setTimeout's single shot isn't separate: no movie uses it
    (void)once;
    return Value(rt.intervals().add(fn, target, method, u32(std::max(ms, 1)), std::move(extra), rt.host().timer()));
}

}  // namespace

void installGlobalFunctions(Runtime& rt, Object* global) {
    global->define("NaN", Value(f64(NAN)), kDontEnum);
    global->define("Infinity", Value(f64(INFINITY)), kDontEnum);
    rt.defineMethod(global, "parseInt", [](Runtime& rt, const Value&, Args args) -> Value {
        if (args.empty()) return Value();
        const bool radixGiven = args.size() > 1;
        return Value(parseIntString(rt.toString(args[0]), radixGiven ? rt.toInt32(args[1]) : 0, radixGiven));
    });

    rt.defineMethod(global, "parseFloat", [](Runtime& rt, const Value&, Args args) -> Value {
        if (args.empty()) return Value();
        return Value(parseFloatPrefix(rt.toString(args[0])));
    });

    rt.defineMethod(global, "isNaN", [](Runtime& rt, const Value&, Args args) -> Value {
        return Value(args.empty() || std::isnan(rt.toNumber(args[0])));
    });

    rt.defineMethod(global, "isFinite", [](Runtime& rt, const Value&, Args args) -> Value {
        return Value(!args.empty() && std::isfinite(rt.toNumber(args[0])));
    });

    rt.defineMethod(global, "escape", [](Runtime& rt, const Value&, Args args) -> Value {
        return args.empty() ? Value() : Value(escape(rt.toString(args[0])));
    });

    rt.defineMethod(global, "unescape", [](Runtime& rt, const Value&, Args args) -> Value {
        return args.empty() ? Value() : Value(unescape(rt.toString(args[0])));
    });

    // trace() called as a function (ASnative 100, 4) [I: like the Trace action, nothing printed]
    rt.defineMethod(global, "trace", [](Runtime& rt, const Value&, Args args) -> Value {
        if (rt.traceLevel() >= 1 && !args.empty()) rt.traceOutput(args[0].isString() ? args[0].string() : "(trace)");
        return Value();
    });

    // ASSetPropFlags(object, names (comma-separated) or null for all, set, clear)
    rt.defineMethod(global, "ASSetPropFlags", [](Runtime& rt, const Value&, Args args) -> Value {
        Object* o = arg(args, 0).object();
        if (!o || args.size() < 2) return Value();
        const u32 set = u32(rt.toInt32(arg(args, 2))), clear = u32(rt.toInt32(arg(args, 3)));
        if (args[1].isNull()) {
            for (auto& [name, p] : o->properties().entries()) setFlags(p, set, clear);
        } else {
            const std::string names = rt.toString(args[1]);
            size_t start = 0;
            while (start <= names.size()) {
                size_t end = names.find(',', start);
                if (end == std::string::npos) end = names.size();
                if (Property* p = o->properties().find(names.substr(start, end - start))) setFlags(*p, set, clear);
                start = end + 1;
            }
        }

        return Value();
    });

    rt.defineMethod(global, "setInterval",
                    [](Runtime& rt, const Value&, Args args) -> Value { return addTimer(rt, args, false); });
    rt.defineMethod(global, "setTimeout",
                    [](Runtime& rt, const Value&, Args args) -> Value { return addTimer(rt, args, true); });
    auto clear = [](Runtime& rt, const Value&, Args args) -> Value {
        if (args.empty()) return Value();
        return Value(rt.intervals().remove(u32(rt.toInt32(args[0]))));
    };
    rt.defineMethod(global, "clearInterval", clear);
    rt.defineMethod(global, "clearTimeout", clear);
}

}  // namespace LyN::FIRe::ActionScript
