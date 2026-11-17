#include "FIRe/ActionScript/ActionNames.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <unistd.h>

#include "Gear/Types.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "Gear/Logging/DebugSwitches.h"

// ActionNames (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ActionNames.cpp                   (no class of its own)
//   Coverage.cpp                      (no class of its own)

namespace LyN::FIRe::ActionScript {

const char* actionName(u8 code) {
    switch (code) {
        case 0x00:
            return "End";
        case 0x04:
            return "NextFrame";
        case 0x05:
            return "PreviousFrame";
        case 0x06:
            return "Play";
        case 0x07:
            return "Stop";
        case 0x08:
            return "ToggleQuality";
        case 0x09:
            return "StopSounds";
        case 0x0A:
            return "Add";
        case 0x0B:
            return "Subtract";
        case 0x0C:
            return "Multiply";
        case 0x0D:
            return "Divide";
        case 0x0E:
            return "Equals";
        case 0x0F:
            return "Less";
        case 0x10:
            return "And";
        case 0x11:
            return "Or";
        case 0x12:
            return "Not";
        case 0x13:
            return "StringEquals";
        case 0x14:
            return "StringLength";
        case 0x15:
            return "StringExtract";
        case 0x17:
            return "Pop";
        case 0x18:
            return "ToInteger";
        case 0x1C:
            return "GetVariable";
        case 0x1D:
            return "SetVariable";
        case 0x20:
            return "SetTarget2";
        case 0x21:
            return "StringAdd";
        case 0x22:
            return "GetProperty";
        case 0x23:
            return "SetProperty";
        case 0x24:
            return "CloneSprite";
        case 0x25:
            return "RemoveSprite";
        case 0x26:
            return "Trace";
        case 0x27:
            return "StartDrag";
        case 0x28:
            return "EndDrag";
        case 0x29:
            return "StringLess";
        case 0x2A:
            return "Throw";
        case 0x2B:
            return "CastOp";
        case 0x2C:
            return "ImplementsOp";
        case 0x2D:
            return "FSCommand2";
        case 0x30:
            return "RandomNumber";
        case 0x31:
            return "MBStringLength";
        case 0x32:
            return "CharToAscii";
        case 0x33:
            return "AsciiToChar";
        case 0x34:
            return "GetTime";
        case 0x35:
            return "MBStringExtract";
        case 0x36:
            return "MBCharToAscii";
        case 0x37:
            return "MBAsciiToChar";
        case 0x3A:
            return "Delete";
        case 0x3B:
            return "Delete2";
        case 0x3C:
            return "DefineLocal";
        case 0x3D:
            return "CallFunction";
        case 0x3E:
            return "Return";
        case 0x3F:
            return "Modulo";
        case 0x40:
            return "NewObject";
        case 0x41:
            return "DefineLocal2";
        case 0x42:
            return "InitArray";
        case 0x43:
            return "InitObject";
        case 0x44:
            return "TypeOf";
        case 0x45:
            return "TargetPath";
        case 0x46:
            return "Enumerate";
        case 0x47:
            return "Add2";
        case 0x48:
            return "Less2";
        case 0x49:
            return "Equals2";
        case 0x4A:
            return "ToNumber";
        case 0x4B:
            return "ToString";
        case 0x4C:
            return "PushDuplicate";
        case 0x4D:
            return "StackSwap";
        case 0x4E:
            return "GetMember";
        case 0x4F:
            return "SetMember";
        case 0x50:
            return "Increment";
        case 0x51:
            return "Decrement";
        case 0x52:
            return "CallMethod";
        case 0x53:
            return "NewMethod";
        case 0x54:
            return "InstanceOf";
        case 0x55:
            return "Enumerate2";
        case 0x60:
            return "BitAnd";
        case 0x61:
            return "BitOr";
        case 0x62:
            return "BitXor";
        case 0x63:
            return "BitLShift";
        case 0x64:
            return "BitRShift";
        case 0x65:
            return "BitURShift";
        case 0x66:
            return "StrictEquals";
        case 0x67:
            return "Greater";
        case 0x68:
            return "StringGreater";
        case 0x69:
            return "Extends";
        case 0x81:
            return "GotoFrame";
        case 0x83:
            return "GetURL";
        case 0x87:
            return "StoreRegister";
        case 0x88:
            return "ConstantPool";
        case 0x8A:
            return "WaitForFrame";
        case 0x8B:
            return "SetTarget";
        case 0x8C:
            return "GoToLabel";
        case 0x8D:
            return "WaitForFrame2";
        case 0x8E:
            return "DefineFunction2";
        case 0x8F:
            return "Try";
        case 0x94:
            return "With";
        case 0x96:
            return "Push";
        case 0x99:
            return "Jump";
        case 0x9A:
            return "GetURL2";
        case 0x9B:
            return "DefineFunction";
        case 0x9D:
            return "If";
        case 0x9E:
            return "Call";
        case 0x9F:
            return "GotoFrame2";
        default:
            return "?";
    }
}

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
