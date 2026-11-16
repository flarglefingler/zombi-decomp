#include "Tools/Fire/fire_matrix.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "FIRe/ActionScript/x87.h"
#include "FIRe/matrix.h"
#include "FIRe/scale_rotation.h"

namespace tools {

namespace {

i32 word(std::istringstream& in) {
    std::string s;
    in >> s;
    return i32(u32(std::strtoul(s.c_str(), nullptr, 16)));
}

fire::Matrix matrix(std::istringstream& in) {
    fire::Matrix m;
    m.a = word(in);
    m.b = word(in);
    m.c = word(in);
    m.d = word(in);
    m.tx = word(in);
    m.ty = word(in);

    return m;
}

std::string text(const std::vector<i32>& words) {
    std::string s;
    char b[16];
    for (size_t i = 0; i < words.size(); i++) {
        std::snprintf(b, sizeof b, i ? " %08x" : "%08x", u32(words[i]));
        s += b;
    }

    return s;
}

std::vector<i32> words(const fire::Matrix& m) { return {m.a, m.b, m.c, m.d, m.tx, m.ty}; }

f64 doubleOf(const std::string& hex) {
    const u64 b = std::strtoull(hex.c_str(), nullptr, 16);
    f64 d;
    std::memcpy(&d, &b, 8);
    return d;
}

std::string bitsOf(f64 d) {
    u64 b;
    std::memcpy(&b, &d, 8);
    char s[24];
    std::snprintf(s, sizeof s, "%016llx", (unsigned long long)b);

    return s;
}

std::string hex32(i32 v) {
    char s[16];
    std::snprintf(s, sizeof s, "%08x", u32(v));
    return s;
}

fire::as::x87::Precision precisionOf(int pc) {
    return pc == 24   ? fire::as::x87::Precision::Single
           : pc == 53 ? fire::as::x87::Precision::Double
                      : fire::as::x87::Precision::Extended;
}

}  // namespace

int fireMatrixCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "can't read %s\n", file);
        return 2;
    }

    std::string line, request;
    int cases = 0, failures = 0, counts[7] = {};
    while (std::getline(in, line)) {
        if (line.compare(0, 4, "out ") != 0) {
            request = line;
            continue;
        }

        std::istringstream rq(request);
        std::string kind;
        rq >> kind;
        std::string got;
        const std::string want = line.substr(4);
        if (kind == "mul") {
            const fire::Matrix p1 = matrix(rq), p2 = matrix(rq);
            got = text(words(fire::Matrix::concat(p1, p2)));
            counts[0]++;
        } else if (kind == "inv") {
            got = text(words(matrix(rq).inverse()));
            counts[1]++;
        } else if (kind == "pt" || kind == "vec") {
            const fire::Matrix m = matrix(rq);
            const i32 x = word(rq), y = word(rq);
            i32 ox = 0, oy = 0;

            if (kind == "pt") {
                m.apply(x, y, ox, oy);
                counts[2]++;
            } else {
                m.applyVector(x, y, ox, oy);
                counts[3]++;
            }

            got = text({ox, oy});
        } else if (kind == "stage") {
            fire::StageRect stage, display;
            stage.xMin = word(rq), stage.xMax = word(rq), stage.yMin = word(rq), stage.yMax = word(rq);
            display.xMin = word(rq), display.xMax = word(rq), display.yMin = word(rq), display.yMax = word(rq);
            u32 shift = 0, mode = 0;
            rq >> shift >> mode;
            const fire::Matrix user = matrix(rq);
            got = text(words(fire::computeStageMatrix(stage, display, shift, mode, user)));
            counts[4]++;
        } else if (kind == "refresh") {
            fire::Matrix m;
            m.a = word(rq), m.b = word(rq), m.c = word(rq), m.d = word(rq);
            const fire::ScaleRotation s = fire::scaleRotationOf(m);
            got = bitsOf(s.xscale) + " " + bitsOf(s.yscale) + " " + bitsOf(s.rotation) + " " + hex32(s.rotation16) +
                  " " + hex32(s.yRotation16);
            counts[5]++;
        } else if (kind == "script") {
            int pc = 0, prop = 0;
            std::string xs, ys, rot, value;

            rq >> pc >> prop >> xs >> ys >> rot;
            fire::ScaleRotation s;
            s.xscale = doubleOf(xs);
            s.yscale = doubleOf(ys);
            s.rotation = doubleOf(rot);
            s.rotation16 = word(rq);
            s.yRotation16 = word(rq);
            rq >> value;
            if (prop == 2) s.xscale = doubleOf(value);
            if (prop == 3) s.yscale = doubleOf(value);
            if (prop == 10) s.rotation = doubleOf(value);
            fire::as::x87::PrecisionScope scope(precisionOf(pc));
            const fire::Matrix m = fire::matrixFromScaleRotation(fire::Matrix{}, s);
            got =
                text({m.a, m.b, m.c, m.d}) + " " + bitsOf(s.xscale) + " " + bitsOf(s.yscale) + " " + bitsOf(s.rotation);
            counts[6]++;
        } else {
            continue;
        }

        cases++;
        if (got != want) {
            failures++;
            if (failures <= 25)
                std::printf("FAIL %s: got '%s', exe '%s'\n", request.c_str(), got.c_str(), want.c_str());
        }
    }

    std::printf("matrix check: %d cases (%d concatenations, %d inverses, %d points, %d vectors, %d stage matrices, "
                "%d scale refreshes, %d scale sets), %d differ\n",
                cases, counts[0], counts[1], counts[2], counts[3], counts[4], counts[5], counts[6], failures);
    return failures ? 1 : 0;
}

}  // namespace tools
