#include "Tools/Fire/fire_ramp.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "FIRe/GradientRamp.h"

namespace Host::Tools {

namespace {

u64 hashTexels(const std::vector<u32>& words) {
    u64 h = 0xCBF29CE484222325ull;
    for (u32 w : words) {
        for (int i = 0; i < 4; i++) {
            h ^= (w >> (8 * i)) & 0xFF;
            h *= 0x100000001B3ull;
        }
    }

    return h;
}

bool parseKey(u32 mode, const std::string& ratios, const std::vector<std::string>& colors,
              LyN::FIRe::GradientKey& key) {
    key = LyN::FIRe::GradientKey{};
    key.mode = u8(mode);
    const size_t n = ratios == "-" ? 0 : ratios.size() / 2;
    if (n > 16 || colors.size() != n) return false;
    key.count = u8(n);
    for (auto& c : key.rgba) c[3] = 255;  // the unused stops, as tag 250's reader leaves them (0xAE3FD0: 0xFF000000)
    for (size_t i = 0; i < n; i++) {
        key.ratio[i] = u8(std::strtoul(ratios.substr(i * 2, 2).c_str(), nullptr, 16));
        const u32 c = u32(std::strtoul(colors[i].c_str(), nullptr, 16));
        key.rgba[i][0] = u8(c >> 24);
        key.rgba[i][1] = u8(c >> 16);
        key.rgba[i][2] = u8(c >> 8);
        key.rgba[i][3] = u8(c);
    }

    return true;
}

}  // namespace

int fireRampCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "can't read %s\n", file);
        return 2;
    }

    std::string line;
    LyN::FIRe::GradientKey key;
    int cases = 0, failures = 0, radial = 0, linear = 0, refused = 0;
    bool haveKey = false;
    while (std::getline(in, line)) {
        std::istringstream ss(line);
        std::string tag;
        ss >> tag;
        if (tag == "ramp") {
            u32 mode = 0, count = 0;
            std::string ratios;
            ss >> mode >> count >> ratios;
            std::vector<std::string> colors;
            for (std::string c; ss >> c;)
                if (c != "-") colors.push_back(c);
            haveKey = parseKey(mode, ratios, colors, key);
        } else if (tag == "out" && haveKey) {
            u32 w = 0, h = 0;
            i32 status = 0;
            std::string hash;

            ss >> w >> h >> status >> hash;
            cases++;
            LyN::FIRe::GradientRamp ramp = LyN::FIRe::makeGradientRamp(key);
            const u64 expected = std::strtoull(hash.c_str(), nullptr, 16);
            const bool sizeOk = ramp.width == w && ramp.height == h;
            const bool texelsOk =
                status == -99 || (ramp.refused == (status != 0) && hashTexels(ramp.pixels) == expected);

            if (key.mode)
                radial++;
            else
                linear++;
            if (ramp.refused) refused++;
            if (!sizeOk || !texelsOk) {
                failures++;
                if (failures <= 20)
                    std::printf("FAIL case %d (mode %u, %u stops): size %ux%u vs %ux%u, texels %s\n", cases, key.mode,
                                key.count, ramp.width, ramp.height, w, h, texelsOk ? "match" : "differ");
            }

            haveKey = false;
        }
    }

    std::printf("%d ramps (%d linear, %d radial, %d refused) against the exe's code, %d differ\n", cases, linear,
                radial, refused, failures);
    return failures ? 1 : 0;
}

int fireRampPrint(int argc, char** argv) {
    if (argc < 2) return 2;
    std::vector<std::string> colors;
    for (int i = 2; i < argc; i++) colors.push_back(argv[i]);
    LyN::FIRe::GradientKey key;
    if (!parseKey(u32(std::atoi(argv[0])), argv[1], colors, key)) return 2;
    const LyN::FIRe::GradientRamp r = LyN::FIRe::makeGradientRamp(key);
    std::printf("%ux%u%s\n", r.width, r.height, r.refused ? " refused" : "");
    for (size_t i = 0; i < r.pixels.size() && i < 4096; i++)
        std::printf("%08x%c", r.pixels[i], (i % 8 == 7) ? '\n' : ' ');
    std::printf("\n");

    return 0;
}

}  // namespace Host::Tools
