#include "Tools/Fire/fire_tess.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "FIRe/Tessellation/coverage.h"
#include "FIRe/Tessellation/Edge.h"
#include "FIRe/Tessellation/fix16.h"
#include "FIRe/Tessellation/mesh.h"
#include "FIRe/Tessellation/scale.h"
#include "FIRe/Tessellation/Segments.h"
#include "FIRe/Tessellation/Stroke.h"

namespace Host::Tools {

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
