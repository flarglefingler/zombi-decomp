#include "render_sort_check.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "K3D/WorldVisuals.h"

namespace Host::Tools {

int renderSortCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("render sort: cannot read %s\n", path);
        return 1;
    }

    std::string line;
    int cases = 0, bad = 0, exchange = 0, radix = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ss(line);
        size_t n = 0;
        ss >> n;
        std::vector<u32> keys(n), expected;
        for (u32& k : keys) {
            std::string hex;
            ss >> hex;
            k = u32(std::strtoul(hex.c_str(), nullptr, 16));
        }

        std::string bar;
        ss >> bar;
        for (u32 i; ss >> i;) expected.push_back(i);
        const std::vector<u32> got = LyN::K3D::renderListSort(keys);
        cases++;
        (n < 60 ? exchange : radix)++;
        if (got != expected) {
            if (bad++ < 5) std::printf("render sort: case %d (%zu entries) differs from the exe's order\n", cases, n);
        }
    }

    std::printf("render sort: %d cases (%d exchange sorts, %d radix sorts), %d differ from the exe's\n", cases,
                exchange, radix, bad);
    return bad == 0 && cases > 0 ? 0 : 1;
}

}  // namespace Host::Tools
