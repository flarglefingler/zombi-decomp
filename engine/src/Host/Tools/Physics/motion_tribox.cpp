#include "Tools/Physics/motion_tribox.h"

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "MotionLibrary/Collision/overlap_triangle_box.h"

namespace Host::Tools {

namespace {

f32 asFloat(const std::string& hex) { return std::bit_cast<f32>(u32(std::strtoul(hex.c_str(), nullptr, 16))); }

}  // namespace

int motionTriboxCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::fprintf(stderr, "motion tribox: cannot read %s\n", path);
        return 2;
    }

    std::string line;
    int cases = 0, failures = 0, overlapping = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream words(line);
        std::vector<std::string> t;
        for (std::string w; words >> w;) t.push_back(w);

        // 12 words (three points, the half extents), '|', the exe's answer
        if (t.size() != 14 || t[12] != "|") {
            std::fprintf(stderr, "motion tribox: bad line %d\n", cases + 1);
            return 2;
        }

        auto v = [&](size_t i) { return Gear::Vec3{asFloat(t[i]), asFloat(t[i + 1]), asFloat(t[i + 2])}; };
        const bool expected = t[13] == "1";
        const bool got = LyN::MotionLibrary::overlapTriangleBox(v(0), v(3), v(6), v(9));

        overlapping += expected;
        if (got != expected && ++failures <= 10)
            std::fprintf(stderr, "tribox case %d: exe %d engine %d | %s\n", cases + 1, int(expected), int(got),
                         line.c_str());
        ++cases;
    }

    std::printf("tribox: %d cases (%d overlapping), %d differ%s\n", cases, overlapping, failures,
                failures ? " FAIL" : " ok");
    return failures ? 1 : 0;
}

}  // namespace Host::Tools
