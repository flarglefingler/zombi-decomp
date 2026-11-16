#include "FIRe/ActionScript/Coverage.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <unistd.h>

#include "Gear/Core/Types.h"
#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::FIRe::ActionScript {

std::string describeCoverage();

namespace {

// ZD_FIRE_COVERAGE=<file>: the totals of a game run, written when it ends
struct Writer {
    Coverage c;
    Writer() {
        if (const char* path = Gear::switchGet("ZD_FIRE_COVERAGE")) {
            c.enabled = true;
            file = path;  // %p: the process id, for the runs of a suite
            const size_t at = file.find("%p");
            if (at != std::string::npos) file.replace(at, 2, std::to_string(getpid()));
        }
    }

    ~Writer() {
        if (file.empty()) return;
        if (std::FILE* f = std::fopen(file.c_str(), "w")) {
            const std::string text = describeCoverage();
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
    }

    std::string file;
};

}  // namespace

Coverage& coverage() {
    static Writer w;
    return w.c;
}

namespace {

std::string kindOf(const Value& v) {
    switch (v.type()) {
        case Value::Type::Undefined:
            return "undefined";
        case Value::Type::Null:
            return "null";
        case Value::Type::Boolean:
            return "boolean";
        case Value::Type::String:
            return v.string().empty() ? "string(empty)" : "string";
        case Value::Type::Number: {
            const f64 n = v.number();
            if (n != n) return "NaN";
            if (std::isinf(n)) return n < 0 ? "-Infinity" : "Infinity";
            if (n != std::floor(n)) return n < 0 ? "fraction<0" : "fraction>0";

            return n < 0 ? "int<0" : n == 0 ? "int=0" : "int>0";
        }
        case Value::Type::Object: {
            static const char* names[] = {"Object",  "Function", "Array", "String",    "Number",
                                          "Boolean", "Stage",    "Super", "TextFormat"};
            return names[size_t(v.object()->cls())];
        }
    }

    return "?";
}

void walk(Object* o, const std::string& path, std::set<Object*>& seen, std::map<std::string, u64>& out, u32 depth,
          std::map<std::string, std::map<std::string, u64>>* signatures = nullptr) {
    if (!o || depth > 4 || !seen.insert(o).second) return;
    if (const NativeFunction* f = dynamic_cast<const NativeFunction*>(o)) {
        u64& n = out[path];
        n += f->calls();
        if (signatures)
            for (const auto& [sig, calls] : f->signatures()) (*signatures)[path][sig] += calls;
    }

    for (const auto& [name, p] : o->properties().entries()) {
        if (p.isVirtual || name == "__proto__" || name == "__constructor__" || name == "constructor") continue;
        if (Object* c = p.value.object())
            walk(c, path.empty() ? name : path + "." + name, seen, out, depth + 1, signatures);
    }
}

}  // namespace

std::string callSignature(const Value& thisVal, Args args) {
    std::string out = "this=" + kindOf(thisVal) + " (";
    for (size_t i = 0; i < args.size(); i++) out += (i ? ", " : "") + kindOf(args[i]);
    return out + ")";
}

bool coverageOn() { return coverage().enabled; }

void noteEvent(const std::string& what) {
    Coverage& c = coverage();
    if (c.enabled) c.events[what]++;
}

std::map<std::string, u64> nativesOf(Runtime& rt) {
    std::map<std::string, u64> out;
    std::set<Object*> seen;
    walk(rt.global(), "", seen, out, 0);
    return out;
}

void collectNativeCoverage(Runtime& rt) {
    Coverage& c = coverage();
    c.runtimes++;
    std::map<std::string, u64> natives;
    std::set<Object*> seen;
    walk(rt.global(), "", seen, natives, 0, &c.signatures);
    for (const auto& [path, n] : natives) c.natives[path] += n;
}

std::string describeCoverage() {
    const Coverage& c = coverage();
    std::string out = Gear::format("actions run, over %llu runtimes:\n", (unsigned long long)c.runtimes);
    for (u32 op = 0; op < 256; op++)
        if (c.actions[op])
            out += Gear::format("    %-18s 0x%02X  %llu\n", actionName(u8(op)), op, (unsigned long long)c.actions[op]);
    const char* const names[3] = {"24-bit", "53-bit", "64-bit"};
    const std::pair<const char*, const NumberCensus*> censuses[3] = {
        {"arithmetic", &c.arithmetic}, {"number formats", &c.formats}, {"decimal parses", &c.parses}};
    out += "x87 (operations at the precision in force; of them, other results at 53 and at 64 bits):\n";
    for (const auto& [what, n] : censuses)
        for (int p = 0; p < 3; p++)
            if (n->total[p])
                out += Gear::format("    %-15s %s  %llu  %llu  %llu\n", what, names[p], (unsigned long long)n->total[p],
                                    (unsigned long long)n->differFromDouble[p],
                                    (unsigned long long)n->differFromExtended[p]);

    out += "natives called:\n";
    for (const auto& [path, n] : c.natives)
        if (n) out += Gear::format("    %-48s %llu\n", path.c_str(), (unsigned long long)n);
    out += "natives never called:\n";
    for (const auto& [path, n] : c.natives)
        if (!n) out += Gear::format("    %s\n", path.c_str());
    out += "native call shapes:\n";
    for (const auto& [path, sigs] : c.signatures)
        for (const auto& [sig, n] : sigs)
            out += Gear::format("    %-40s %-60s %llu\n", path.c_str(), sig.c_str(), (unsigned long long)n);
    out += "events:\n";
    for (const auto& [what, n] : c.events) out += Gear::format("    %-48s %llu\n", what.c_str(), (unsigned long long)n);

    return out;
}

}  // namespace LyN::FIRe::ActionScript
