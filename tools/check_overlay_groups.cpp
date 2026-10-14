// Host-only selection compatibility/validation. No game data or GPU needed.
// c++ -std=c++17 -Iengine/src -Iengine/src/host tools/check_overlay_groups.cpp \
//   engine/src/host/devconsole/registry.cpp -o /tmp/zd-overlay-groups
#include <cassert>
#include <cstdio>
#include "devconsole/overlay_groups.h"
#include "devconsole/registry.h"

int main() {
    using namespace devconsole::overlay_group;
    assert(parse("0") == parse("off"));
    assert(parse("1") == parse("build"));
    assert(parse("2") == parse("info"));
    assert(parse("3") == parse("info,scene,profiler,logs"));
    assert(parse("4") == parse("info,zombinfo"));
    assert(parse("5") == parse("all"));
    assert(parse("all") == parse("build,info,scene,profiler,logs,zombinfo"));
    assert(parse(" profiler, ZOMBINFO,profiler ") == (profiler | zombinfo));
    assert(parse("logs") == logs);
    assert(parse("scene") == scene);
    for (const char* invalid : {"", "6", "-1", "info,", ",info", "info,,logs", "info,typo", "all,info", "off,logs"})
        assert(!parse(invalid));

    // Invalid groups fail before the setter; a bad command cannot hide a working overlay.
    std::string value = "profiler,zombinfo", normalized, error;
    auto var = devconsole::bindString("dev_overlay", &value, "");
    var.validate = [](const std::string& s, std::string& e) {
        if (parse(s)) return true;
        e = "unknown overlay group";
        return false;
    };
    if (devconsole::checkValue(var, "info,typo", normalized, error)) var.set(normalized);
    assert(value == "profiler,zombinfo" && !error.empty());
    assert(devconsole::checkValue(var, "0", normalized, error));
    var.set(normalized);
    assert(value == "0");
    float scale = 1;
    auto size = devconsole::bindFloat("dev_overlay_scale", &scale, "", 1, .5f, 2);
    for (const char* invalid : {"nan", "inf", "0", "-1", "2.1"})
        assert(!devconsole::checkValue(size, invalid, normalized, error));
    assert(devconsole::checkValue(size, "0.75", normalized, error));
    size.set(normalized);
    assert(scale == .75f);
    std::puts("PASS: numeric presets, independent groups, validation, scale bounds");
}
