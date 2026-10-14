#pragma once

#include <cctype>
#include <optional>
#include <string_view>

#include "core/types.h"

namespace devconsole {

// Host overlay groups; the numeric presets retain their original contents.
namespace overlay_group {
constexpr u32 build = 1 << 0, info = 1 << 1, scene = 1 << 2,
              profiler = 1 << 3, logs = 1 << 4, zombinfo = 1 << 5;
constexpr u32 all = build | info | scene | profiler | logs | zombinfo;

inline std::optional<u32> parse(std::string_view value) {
    auto trim = [](std::string_view s) {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
        return s;
    };
    auto equal = [](std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (std::tolower(static_cast<unsigned char>(a[i])) != b[i]) return false;
        return true;
    };
    value = trim(value);
    if (value.size() == 1 && value[0] >= '0' && value[0] <= '5') {
        constexpr u32 presets[]{0, build, build | info, all & ~zombinfo,
                                build | info | zombinfo, all};
        return presets[value[0] - '0'];
    }
    if (equal(value, "off")) return 0;
    if (equal(value, "all")) return all;
    u32 groups = 0;
    for (;;) {
        const auto comma = value.find(',');
        const auto name = trim(value.substr(0, comma));
        if (equal(name, "build")) groups |= build;
        else if (equal(name, "info")) groups |= build | info;
        else if (equal(name, "scene")) groups |= scene;
        else if (equal(name, "profiler")) groups |= profiler;
        else if (equal(name, "logs")) groups |= logs;
        else if (equal(name, "zombinfo")) groups |= zombinfo;
        else return std::nullopt;
        if (comma == std::string_view::npos) return groups;
        value.remove_prefix(comma + 1);
    }
}
}  // namespace overlay_group
}  // namespace devconsole
