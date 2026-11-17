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

// The AVM1 action names and the ActionScript coverage census.
//   actionName            the name of an action code (the table below is the SWF specification's, [V])
//   Coverage              the process-wide totals of which actions ran and which natives were called
//   describeCoverage      those totals as text, written at exit when ZD_FIRE_COVERAGE is set
// Was: ActionNames.cpp / Coverage.cpp
// Specified by docs/formats/fire.md 8.10 (the coverage) and 8.11 (the number census).

namespace LyN::FIRe::ActionScript {

// Columns: case <action code>: return "<the specification's name of the action>".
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

// How deep walk() follows an object's properties looking for natives
// [I] 4 levels, a guard against cycles and deep graphs: nothing in the exe is traced for it
constexpr u32 kNativeWalkMaxDepth = 4;

// ZD_FIRE_COVERAGE=<file>: the totals of a game run, written when it ends
struct Writer {
    Coverage totals;

    Writer() {
        if (const char* path = Gear::switchGet("ZD_FIRE_COVERAGE")) {
            totals.enabled = true;
            file = path;  // %p: the process id, for the runs of a suite
            const size_t at = file.find("%p");

            if (at != std::string::npos) file.replace(at, 2, std::to_string(getpid()));
        }
    }

    ~Writer() {
        if (file.empty()) return;

        if (std::FILE* outFile = std::fopen(file.c_str(), "w")) {
            const std::string text = describeCoverage();
            std::fwrite(text.data(), 1, text.size(), outFile);
            std::fclose(outFile);
        }
    }

    std::string file;
};

}  // namespace

Coverage& coverage() {
    static Writer writer;
    return writer.totals;
}

namespace {

std::string kindOf(const Value& value) {
    switch (value.type()) {
        case Value::Type::Undefined:
            return "undefined";
        case Value::Type::Null:
            return "null";
        case Value::Type::Boolean:
            return "boolean";
        case Value::Type::String:
            return value.string().empty() ? "string(empty)" : "string";
        case Value::Type::Number: {
            const f64 number = value.number();

            if (number != number) return "NaN";
            if (std::isinf(number)) return number < 0 ? "-Infinity" : "Infinity";
            if (number != std::floor(number)) return number < 0 ? "fraction<0" : "fraction>0";

            // Kept as a nested ternary: an if chain here compiles to other instructions
            return number < 0 ? "int<0" : number == 0 ? "int=0" : "int>0";
        }
        case Value::Type::Object: {
            static const char* names[] = {"Object",  "Function", "Array", "String",    "Number",
                                          "Boolean", "Stage",    "Super", "TextFormat"};

            return names[size_t(value.object()->cls())];
        }
    }

    return "?";
}

void walk(Object* object, const std::string& path, std::set<Object*>& seen, std::map<std::string, u64>& out, u32 depth,
          std::map<std::string, std::map<std::string, u64>>* signatures = nullptr) {
    if (!object || depth > kNativeWalkMaxDepth || !seen.insert(object).second) return;

    if (const NativeFunction* native = dynamic_cast<const NativeFunction*>(object)) {
        u64& nativeCalls = out[path];
        nativeCalls += native->calls();

        if (signatures) {
            for (const auto& [signature, calls] : native->signatures()) (*signatures)[path][signature] += calls;
        }
    }

    for (const auto& [name, property] : object->properties().entries()) {
        if (property.isVirtual || name == "__proto__" || name == "__constructor__" || name == "constructor") continue;

        if (Object* child = property.value.object()) {
            walk(child, path.empty() ? name : path + "." + name, seen, out, depth + 1, signatures);
        }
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
    Coverage& totals = coverage();

    if (totals.enabled) totals.events[what]++;
}

std::map<std::string, u64> nativesOf(Runtime& runtime) {
    std::map<std::string, u64> out;
    std::set<Object*> seen;
    walk(runtime.global(), "", seen, out, 0);

    return out;
}

void collectNativeCoverage(Runtime& runtime) {
    Coverage& totals = coverage();
    totals.runtimes++;

    std::map<std::string, u64> natives;
    std::set<Object*> seen;
    walk(runtime.global(), "", seen, natives, 0, &totals.signatures);

    for (const auto& [path, calls] : natives) totals.natives[path] += calls;
}

// describeCoverage is about 60 lines of one flat sequence of report sections: no cut is needed.
std::string describeCoverage() {
    const Coverage& totals = coverage();
    std::string out = Gear::format("actions run, over %llu runtimes:\n", (unsigned long long)totals.runtimes);

    for (u32 op = 0; op < kActionCodeCount; op++) {
        if (totals.actions[op]) {
            out += Gear::format("    %-18s 0x%02X  %llu\n", actionName(u8(op)), op,
                                (unsigned long long)totals.actions[op]);
        }
    }

    const char* const names[kCensusPrecisionCount] = {"24-bit", "53-bit", "64-bit"};
    const std::pair<const char*, const NumberCensus*> censuses[] = {
        {"arithmetic", &totals.arithmetic}, {"number formats", &totals.formats}, {"decimal parses", &totals.parses}};
    out += "x87 (operations at the precision in force; of them, other results at 53 and at 64 bits):\n";

    for (const auto& [what, census] : censuses) {
        for (int precision = 0; precision < int(kCensusPrecisionCount); precision++) {
            if (census->total[precision]) {
                out += Gear::format("    %-15s %s  %llu  %llu  %llu\n", what, names[precision],
                                    (unsigned long long)census->total[precision],
                                    (unsigned long long)census->differFromDouble[precision],
                                    (unsigned long long)census->differFromExtended[precision]);
            }
        }
    }

    out += "natives called:\n";

    for (const auto& [path, calls] : totals.natives) {
        if (calls) out += Gear::format("    %-48s %llu\n", path.c_str(), (unsigned long long)calls);
    }

    out += "natives never called:\n";

    for (const auto& [path, calls] : totals.natives) {
        if (!calls) out += Gear::format("    %s\n", path.c_str());
    }

    out += "native call shapes:\n";

    for (const auto& [path, signatures] : totals.signatures) {
        for (const auto& [signature, calls] : signatures) {
            out += Gear::format("    %-40s %-60s %llu\n", path.c_str(), signature.c_str(), (unsigned long long)calls);
        }
    }

    out += "events:\n";

    for (const auto& [what, calls] : totals.events) {
        out += Gear::format("    %-48s %llu\n", what.c_str(), (unsigned long long)calls);
    }

    return out;
}

}  // namespace LyN::FIRe::ActionScript
