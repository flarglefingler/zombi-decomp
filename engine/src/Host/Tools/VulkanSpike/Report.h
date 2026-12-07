#pragma once

#include <cstdio>
#include <string>

// What a spike run says: a line per result, and how many of them failed (the exit status).
namespace Host::Render::Vulkan::Spike {

struct Report {
    int failures = 0;

    void line(bool ok, const char* name, const std::string& text) {
        std::printf("%-5s %-38s %s\n", ok ? "ok" : "FAIL", name, text.c_str());
        if (!ok) failures++;
    }

    // A line that is information only (the device, the sizes)
    void note(const char* name, const std::string& text) { std::printf("      %-38s %s\n", name, text.c_str()); }
};

}  // namespace Host::Render::Vulkan::Spike
