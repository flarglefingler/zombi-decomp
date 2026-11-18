#include "Tools/Fire/FireChecks.h"


#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>

#include "FIRe/ActionScript/X87.h"
#include "FIRe/Matrix.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/NumberString.h"
#include "FIRe/Draw.h"
#include "FIRe/Tessellation/Mesh.h"
#include "FIRe/Tessellation/Edge.h"
#include "FIRe/Tessellation/Fix16Math.h"
#include "FIRe/Tessellation/Stroke.h"

// FireChecks (source): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   fire_matrix.cpp               (no class of its own)
//   fire_number.cpp               (no class of its own)
//   fire_ramp.cpp                 (no class of its own)
//   fire_tess.cpp                 (no class of its own)

namespace Host::Tools {

namespace {

i32 word(std::istringstream& in) {
    std::string s;
    in >> s;
    return i32(u32(std::strtoul(s.c_str(), nullptr, 16)));
}

LyN::FIRe::Matrix matrix(std::istringstream& in) {
    LyN::FIRe::Matrix m;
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

std::vector<i32> words(const LyN::FIRe::Matrix& m) { return {m.a, m.b, m.c, m.d, m.tx, m.ty}; }

f64 doubleOf(const std::string& hex) {
    const u64 b = std::strtoull(hex.c_str(), nullptr, 16);
    f64 d;
    std::memcpy(&d, &b, 8);
    return d;
}

std::string bitsText(f64 d) {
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

LyN::FIRe::ActionScript::x87::Precision precisionOf(int pc) {
    return pc == 24   ? LyN::FIRe::ActionScript::x87::Precision::Single
           : pc == 53 ? LyN::FIRe::ActionScript::x87::Precision::Double
                      : LyN::FIRe::ActionScript::x87::Precision::Extended;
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
            const LyN::FIRe::Matrix p1 = matrix(rq), p2 = matrix(rq);
            got = text(words(LyN::FIRe::Matrix::concat(p1, p2)));
            counts[0]++;
        } else if (kind == "inv") {
            got = text(words(matrix(rq).inverse()));
            counts[1]++;
        } else if (kind == "pt" || kind == "vec") {
            const LyN::FIRe::Matrix m = matrix(rq);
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
            LyN::FIRe::StageRect stage, display;
            stage.xMin = word(rq), stage.xMax = word(rq), stage.yMin = word(rq), stage.yMax = word(rq);
            display.xMin = word(rq), display.xMax = word(rq), display.yMin = word(rq), display.yMax = word(rq);
            u32 shift = 0, mode = 0;
            rq >> shift >> mode;
            const LyN::FIRe::Matrix user = matrix(rq);
            got = text(words(LyN::FIRe::computeStageMatrix(stage, display, shift, mode, user)));
            counts[4]++;
        } else if (kind == "refresh") {
            LyN::FIRe::Matrix m;
            m.a = word(rq), m.b = word(rq), m.c = word(rq), m.d = word(rq);
            const LyN::FIRe::ScaleRotation s = LyN::FIRe::scaleRotationOf(m);
            got = bitsText(s.xscale) + " " + bitsText(s.yscale) + " " + bitsText(s.rotation) + " " +
                  hex32(s.rotation16) + " " + hex32(s.yRotation16);
            counts[5]++;
        } else if (kind == "script") {
            int pc = 0, prop = 0;
            std::string xs, ys, rot, value;

            rq >> pc >> prop >> xs >> ys >> rot;
            LyN::FIRe::ScaleRotation s;
            s.xscale = doubleOf(xs);
            s.yscale = doubleOf(ys);
            s.rotation = doubleOf(rot);
            s.rotation16 = word(rq);
            s.yRotation16 = word(rq);
            rq >> value;
            if (prop == 2) s.xscale = doubleOf(value);
            if (prop == 3) s.yscale = doubleOf(value);
            if (prop == 10) s.rotation = doubleOf(value);
            LyN::FIRe::ActionScript::x87::PrecisionScope scope(precisionOf(pc));
            const LyN::FIRe::Matrix m = LyN::FIRe::matrixFromScaleRotation(LyN::FIRe::Matrix{}, s);
            got = text({m.a, m.b, m.c, m.d}) + " " + bitsText(s.xscale) + " " + bitsText(s.yscale) + " " +
                  bitsText(s.rotation);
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

namespace {

using LyN::FIRe::ActionScript::x87::Extended;
using LyN::FIRe::ActionScript::x87::Precision;

Precision precisionOfControlWord(int pc) {
    switch (pc) {
        case 24:
            return Precision::Single;
        case 53:
            return Precision::Double;
        default:
            return Precision::Extended;
    }
}


u64 bitsOf(f64 d) {
    u64 b;
    std::memcpy(&b, &d, 8);
    return b;
}

std::string hexBytes(const u8* p, int n) {
    std::string s;
    char b[3];
    for (int i = 0; i < n; i++) {
        std::snprintf(b, sizeof b, "%02x", p[i]);
        s += b;
    }

    return s;
}

std::string unhex(const std::string& s) {
    std::string out;
    if (s == "-") return out;
    for (size_t i = 0; i + 1 < s.size(); i += 2) out.push_back(char(std::strtoul(s.substr(i, 2).c_str(), nullptr, 16)));
    return out;
}

}  // namespace

int fireNumberCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "can't read %s\n", file);
        return 2;
    }

    std::string line, request;
    int cases = 0, failures = 0, counts[5] = {};
    while (std::getline(in, line)) {
        if (line.compare(0, 4, "out ") != 0) {
            request = line;
            continue;
        }

        std::istringstream rq(request);
        std::string kind;
        int pc = 0;

        rq >> kind >> pc;
        LyN::FIRe::ActionScript::x87::PrecisionScope scope(precisionOfControlWord(pc));
        bool ok = false;
        std::string got;
        const std::string want = line.substr(4);

        if (kind == "fmt") {
            std::string bits;
            rq >> bits;
            got = LyN::FIRe::ActionScript::numberToString(doubleOf(bits));
            ok = got == want;
            counts[0]++;
        } else if (kind == "parse") {
            int strict = 0;
            std::string text;
            rq >> strict >> text;
            f64 value = 0;
            const std::string t = unhex(text);
            const bool parsed = LyN::FIRe::ActionScript::parseDecimal(t.c_str(), strict != 0, value);
            char b[64];

            std::snprintf(b, sizeof b, "%d %016llx", parsed ? 1 : 0, (unsigned long long)(parsed ? bitsOf(value) : 0));
            got = b;
            ok = got == want;
            counts[1]++;
        } else if (kind == "op") {
            std::string name, a, b;
            rq >> name >> a >> b;
            const Extended x = Extended::fromDouble(doubleOf(a)), y = Extended::fromDouble(doubleOf(b));
            const Precision p = precisionOfControlWord(pc);
            Extended r;

            if (name == "add")
                r = Extended::add(x, y, p);
            else if (name == "sub")
                r = Extended::sub(x, y, p);
            else if (name == "mul")
                r = Extended::mul(x, y, p);
            else
                r = Extended::div(x, y, p);
            u8 ext[10];
            r.toBytes(ext);
            char buf[32];
            std::snprintf(buf, sizeof buf, "%016llx ", (unsigned long long)bitsOf(r.toDouble()));
            got = buf + hexBytes(ext, 10);
            ok = got == want;
            counts[2]++;
        } else if (kind == "scale") {
            int n = 0;
            std::string bits;

            rq >> n >> bits;
            u8 ext[10];
            LyN::FIRe::ActionScript::scale10(n, doubleOf(bits)).toBytes(ext);
            got = hexBytes(ext, 10);
            ok = got == want;
            counts[3]++;
        } else if (kind == "ftol") {
            std::string bits;
            rq >> bits;
            char b[16];
            std::snprintf(b, sizeof b, "%08x",
                          (unsigned)LyN::FIRe::ActionScript::x87::ftol(Extended::fromDouble(doubleOf(bits))));
            got = b;
            ok = got == want;
            counts[4]++;
        } else {
            continue;
        }

        cases++;
        if (!ok) {
            failures++;
            if (failures <= 25)
                std::printf("FAIL %s: got '%s', exe '%s'\n", request.c_str(), got.c_str(), want.c_str());
        }
    }

    std::printf(
        "%d cases against the exe's code (%d formats, %d parses, %d operations, %d scalings, %d truncations), %d differ\n",
        cases, counts[0], counts[1], counts[2], counts[3], counts[4], failures);
    return failures ? 1 : 0;
}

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

namespace {

using namespace LyN::FIRe::Tessellation;

// FNV-1a over the 32-bit words, as the generator hashes the exe's output
u64 hashWords(const std::vector<u32>& words) {
    u64 h = 0xCBF29CE484222325ull;
    for (u32 w : words) {
        for (int i = 0; i < 4; i++) {
            h ^= (w >> (8 * i)) & 0xFF;
            h *= 0x100000001B3ull;
        }
    }

    return h;
}

u32 bitsOf(f32 f) {
    u32 u;
    std::memcpy(&u, &f, 4);
    return u;
}

struct Counter {
    int cases = 0, failures = 0;
    void fail(const std::string& what) {
        failures++;
        if (failures <= 20) std::printf("FAIL %s\n", what.c_str());
    }
};

Path readPath(std::istringstream& ss) {
    int n = 0;
    Path p;
    ss >> n >> p.x0 >> p.y0;
    for (int i = 1; i < n; i++) {
        PathNode nd;
        ss >> nd.cx >> nd.cy >> nd.ex >> nd.ey;
        p.nodes.push_back(nd);
    }

    return p;
}

}  // namespace

int fireTessCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::printf("fire-tess-check: can't open %s\n", file);
        return 1;
    }

    Counter c;
    std::string line;
    std::vector<std::string> pending;
    while (std::getline(in, line)) pending.push_back(line);

    size_t i = 0;
    while (i < pending.size()) {
        std::istringstream ss(pending[i]);
        std::string tag;
        ss >> tag;
        if (tag.empty() || tag[0] == '#') {
            i++;
            continue;
        }

        long long a = 0, b = 0, d = 0, e = 0, r = 0;
        if (tag == "isqrt") {
            ss >> a >> r;
            c.cases++;
            if (isqrt(u32(a)) != u32(r)) c.fail(Gear::format("isqrt %lld", a));
            i++;
        } else if (tag == "mscale") {
            long long cc;
            ss >> a >> b >> cc >> d >> r;
            const i32 m[4] = {i32(a), i32(b), i32(cc), i32(d)};
            c.cases++;
            if (matrixScale(m) != u32(r)) c.fail(Gear::format("mscale %lld %lld %lld %lld", a, b, cc, d));
            i++;
        } else if (tag == "exp") {
            ss >> a >> b >> r;
            c.cases++;
            if (scaleExponent(i32(a), i32(b)) != int(r)) c.fail(Gear::format("exp %lld %lld", a, b));
            i++;
        } else if (tag == "at") {
            ss >> a >> b >> r;
            c.cases++;
            if (scaleAtExponent(i32(b), int(a)) != i32(r)) c.fail(Gear::format("at %lld %lld", a, b));
            i++;
        } else if (tag == "inv") {
            ss >> a >> r;
            c.cases++;
            if (inverseScale(i32(a)) != u32(r)) c.fail(Gear::format("inv %lld", a));
            i++;
        } else if (tag == "fills") {
            long long scale = 0, count = 0;
            ss >> scale >> count;
            std::vector<FillPaths> fills;
            std::vector<u64> expectedHash;
            std::vector<size_t> expectedSize;
            const std::string head = pending[i++];
            while (i < pending.size()) {
                std::istringstream ls(pending[i]);
                std::string t;
                ls >> t;
                if (t == "fill") {
                    int flags = 0, np = 0;
                    ls >> flags >> np;
                    fills.emplace_back();
                    fills.back().flags = u8(flags);
                } else if (t == "path") {
                    fills.back().paths.push_back(readPath(ls));
                } else if (t == "out") {
                    size_t n;
                    std::string h;
                    ls >> n >> h;
                    expectedSize.push_back(n);
                    expectedHash.push_back(std::stoull(h, nullptr, 16));
                } else {
                    break;
                }

                i++;
            }

            c.cases++;
            const auto got = tessellateFills(fills, u32(scale));
            std::vector<std::vector<u32>> mine;
            for (const auto& v : got) {
                if (v.empty()) continue;
                std::vector<u32> w;
                for (f32 f : v) w.push_back(bitsOf(f));
                mine.push_back(std::move(w));
            }

            bool ok = mine.size() == expectedHash.size();
            for (size_t k = 0; ok && k < mine.size(); k++)
                ok = mine[k].size() == expectedSize[k] && hashWords(mine[k]) == expectedHash[k];
            if (!ok) c.fail(head);
        } else if (tag == "stroke") {
            long long width = 0, nodes = 0, cc;
            i32 m[4];
            std::string h;

            ss >> width >> a >> b >> cc >> d >> nodes >> h;
            m[0] = i32(a);
            m[1] = i32(b);
            m[2] = i32(cc);
            m[3] = i32(d);
            FillPaths record;
            const std::string head = pending[i++];
            while (i < pending.size()) {
                std::istringstream ls(pending[i]);
                std::string t;
                ls >> t;
                if (t != "path") break;
                record.paths.push_back(readPath(ls));
                i++;
            }

            c.cases++;
            Arena arena;
            EdgeNode* oldest = strokeEdges(arena, m, record, u16(width));
            std::vector<EdgeNode*> chain;

            for (EdgeNode* n = oldest; n; n = n->order) chain.push_back(n);
            std::reverse(chain.begin(), chain.end());  // the exe's list, newest first
            std::vector<u32> words;
            for (const EdgeNode* n : chain) {
                words.insert(words.end(), {u32(n->x0), u32(n->y0), u32(n->cx), u32(n->cy), u32(n->x1), u32(n->y1),
                                           u32(n->straight), u32(n->level), u32(u8(n->direction))});
            }

            if (chain.size() != size_t(nodes) || hashWords(words) != std::stoull(h, nullptr, 16)) c.fail(head);
        } else {
            i++;
        }

        (void)e;
    }

    std::printf("fire-tess-check: %d cases, %d differences\n", c.cases, c.failures);
    std::printf("branches reached by the cases:\n%s", coverage().describe().c_str());

    // the branches the nine movies' shapes reach (zd_fire --tess-all --tess-coverage, the regression's
    // fire_tess_reached) must be among the cases'
    const Coverage& v = coverage();
    const struct {
        const char* name;
        u64 count;
    } required[] = {
        {"halvings", v.halvings},
        {"clampedControls", v.clampedControls},
        {"flatCurves", v.flatCurves},
        {"swappedEdges", v.swappedEdges},
        {"flushes", v.flushes},
        {"windingFlushes", v.windingFlushes},
        {"startFlushes", v.startFlushes},
        {"endFlushes", v.endFlushes},
        {"orderFlushes", v.orderFlushes},
        {"resorts", v.resorts},
        {"bandsExtended", v.bandsExtended},
        {"bandsContinued", v.bandsContinued},
        {"regionsNew", v.regionsNew},
        {"turnRounds", v.turnRounds},
        {"hairlineFans", v.hairlineFans},
        {"strokes", v.strokes},
        {"strokeLines", v.strokeLines},
        {"strokeHinted", v.strokeHinted},
        {"joinArcs", v.joinArcs},
        {"joinLines", v.joinLines},
        {"capsOpen", v.capsOpen},
        {"pathsClosed", v.pathsClosed},
    };

    for (const auto& r : required) {
        if (r.count == 0) {
            std::printf("FAIL the movies reach %s and no case does\n", r.name);
            c.failures++;
        }
    }

    return c.failures ? 1 : 0;
}

}  // namespace Host::Tools
