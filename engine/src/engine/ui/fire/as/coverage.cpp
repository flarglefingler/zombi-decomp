#include "fire/as/coverage.h"

#include <cstdio>
#include <cstdlib>
#include <set>
#include <unistd.h>

#include "core/types.h"
#include "fire/as/action_names.h"
#include "fire/as/function.h"
#include "fire/as/object.h"
#include "fire/as/runtime.h"

namespace fire::as {

std::string describeCoverage();

namespace {

// ZD_FIRE_COVERAGE=<file>: the totals of a game run, written when it ends
struct Writer {
    Coverage c;
    Writer() {
        if (const char* path = std::getenv("ZD_FIRE_COVERAGE")) {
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

void walk(Object* o, const std::string& path, std::set<Object*>& seen, std::map<std::string, u64>& out, u32 depth) {
    if (!o || depth > 4 || !seen.insert(o).second) return;
    if (const NativeFunction* f = dynamic_cast<const NativeFunction*>(o)) {
        u64& n = out[path];
        n += f->calls();
    }
    for (const auto& [name, p] : o->properties().entries()) {
        if (p.isVirtual || name == "__proto__" || name == "__constructor__" || name == "constructor") continue;
        if (Object* c = p.value.object()) walk(c, path.empty() ? name : path + "." + name, seen, out, depth + 1);
    }
}

}  // namespace

std::map<std::string, u64> nativesOf(Runtime& rt) {
    std::map<std::string, u64> out;
    std::set<Object*> seen;
    walk(rt.global(), "", seen, out, 0);
    return out;
}

void collectNativeCoverage(Runtime& rt) {
    Coverage& c = coverage();
    c.runtimes++;
    for (const auto& [path, n] : nativesOf(rt)) c.natives[path] += n;
}

std::string describeCoverage() {
    const Coverage& c = coverage();
    std::string out = core::format("actions run, over %llu runtimes:\n", (unsigned long long)c.runtimes);
    for (u32 op = 0; op < 256; op++)
        if (c.actions[op]) out += core::format("    %-18s 0x%02X  %llu\n", actionName(u8(op)), op, (unsigned long long)c.actions[op]);
    const char* const names[3] = {"24-bit", "53-bit", "64-bit"};
    const std::pair<const char*, const NumberCensus*> censuses[3] = {
        {"arithmetic", &c.arithmetic}, {"number formats", &c.formats}, {"decimal parses", &c.parses}};
    out += "x87 (operations at the precision in force; of them, other results at 53 and at 64 bits):\n";
    for (const auto& [what, n] : censuses)
        for (int p = 0; p < 3; p++)
            if (n->total[p])
                out += core::format("    %-15s %s  %llu  %llu  %llu\n", what, names[p], (unsigned long long)n->total[p],
                                    (unsigned long long)n->differFromDouble[p], (unsigned long long)n->differFromExtended[p]);
    out += "natives called:\n";
    for (const auto& [path, n] : c.natives)
        if (n) out += core::format("    %-48s %llu\n", path.c_str(), (unsigned long long)n);
    out += "natives never called:\n";
    for (const auto& [path, n] : c.natives)
        if (!n) out += core::format("    %s\n", path.c_str());
    return out;
}

}  // namespace fire::as
