#include "Tools/Nav/nav_edge_check.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "Gear/Core/Types.h"
#include "Pilot/EdgeLinkGeometry.h"
#include "Pilot/Geometry.h"

namespace Host::Tools {

namespace {

using LyN::Pilot::Vec4;

f32 fromBits(u32 b) {
    f32 f;
    std::memcpy(&f, &b, sizeof f);
    return f;
}

u32 toBits(f32 f) {
    u32 b;
    std::memcpy(&b, &f, sizeof b);
    return b;
}

Vec4 vec(const std::vector<u32>& w, size_t at) {
    return {fromBits(w[at]), fromBits(w[at + 1]), fromBits(w[at + 2]), fromBits(w[at + 3])};
}

void put(std::vector<u32>* out, const Vec4& v) {
    for (f32 f : {v.x, v.y, v.z, v.w}) out->push_back(toBits(f));
}

// a zero's sign is not compared (the exe's SSE code and the engine's can disagree on it)
bool same(u32 a, u32 b) { return a == b || ((a & 0x7FFFFFFF) == 0 && (b & 0x7FFFFFFF) == 0); }

}  // namespace

int edgeGoldenCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::fprintf(stderr, "cannot read %s\n", path);
        return 2;
    }

    std::string line;
    size_t cases = 0, bad = 0;
    std::vector<std::string> routines;
    std::vector<size_t> counts;
    while (std::getline(in, line)) {
        std::istringstream ss(line);
        std::string name;
        size_t nIn = 0, nOut = 0;

        ss >> name >> nIn;
        std::vector<u32> w(nIn), want;
        for (u32& x : w) {
            std::string t;
            ss >> t;
            x = u32(std::strtoul(t.c_str(), nullptr, 16));
        }

        ss >> nOut;
        want.resize(nOut);
        for (u32& x : want) {
            std::string t;
            ss >> t;
            x = u32(std::strtoul(t.c_str(), nullptr, 16));
        }

        std::vector<u32> got;
        if (name == "tri") {
            got.push_back(LyN::Pilot::pointInTriangle(vec(w, 0), vec(w, 4), vec(w, 8), vec(w, 12), fromBits(w[16])));
        } else if (name == "isx") {
            Vec4 p;
            const bool r = LyN::Pilot::segmentIntersectXY(vec(w, 0), vec(w, 4), vec(w, 8), vec(w, 12), &p);
            got.push_back(r);
            put(&got, r ? p : vec(want, 1));  // (the exe leaves the point alone when they don't cross)
        } else if (name == "cls") {
            Vec4 p;
            f32 t = 0;
            const f32 d2 = LyN::Pilot::closestOnSegment(vec(w, 0), vec(w, 4), vec(w, 8), &p, &t);

            got.push_back(toBits(d2));
            put(&got, p);
            got.push_back(toBits(t));
        } else if (name == "cov") {
            u8 count = u8(w[12]);
            Vec4 last = vec(w, 13);
            const bool r = LyN::Pilot::segmentCovers(vec(w, 0), vec(w, 4), vec(w, 8), &count, &last, fromBits(w[17]));

            got.push_back(r);
            got.push_back(count);
            put(&got, last);
        } else if (name == "ovl") {
            got.push_back(LyN::Pilot::segmentsOverlap(vec(w, 0), vec(w, 4), vec(w, 8), vec(w, 12), fromBits(w[16]),
                                                      fromBits(w[17])));
        } else if (name == "clip") {
            const Vec4 v[3] = {vec(w, 13), vec(w, 17), vec(w, 21)};
            u8 count = u8(w[25]);
            Vec4 pts[2] = {vec(w, 26), vec(w, 30)};
            const bool r = LyN::Pilot::clipEdges(vec(w, 0), vec(w, 4), vec(w, 8), fromBits(w[12]), v, &count, pts);

            got.push_back(r);
            got.push_back(count);
            put(&got, pts[0]);
            put(&got, pts[1]);
        } else if (name == "sat") {
            LyN::Pilot::BoxQuery q;
            q.centre = vec(w, 0);
            for (int i = 0; i < 3; i++) q.axis[i] = vec(w, size_t(4 + 4 * i));
            q.half = vec(w, 16);
            got.push_back(LyN::Pilot::boxMeetsTriangle(q, vec(w, 20), vec(w, 24), vec(w, 28)));
        } else if (name == "box") {
            LyN::Pilot::BoxQuery q;
            LyN::Pilot::segmentBox(vec(w, 0), vec(w, 4), fromBits(w[8]), fromBits(w[9]), &q);
            put(&got, q.centre);
            for (int i = 0; i < 3; i++) put(&got, q.axis[i]);
            put(&got, q.half);
        } else {
            continue;
        }

        cases++;
        bool ok = got.size() == want.size();
        for (size_t i = 0; ok && i < got.size(); i++) ok = same(got[i], want[i]);
        size_t k = 0;
        for (; k < routines.size(); k++)
            if (routines[k] == name) break;
        if (k == routines.size()) {
            routines.push_back(name);
            counts.push_back(0);
        }

        counts[k]++;
        if (!ok) {
            bad++;
            if (bad <= 12) {
                std::printf("MISMATCH %s:", name.c_str());
                for (size_t i = 0; i < got.size() && i < want.size(); i++)
                    if (!same(got[i], want[i])) std::printf(" [%zu] got %08X want %08X", i, got[i], want[i]);
                std::printf("\n");
            }
        }
    }

    for (size_t k = 0; k < routines.size(); k++) std::printf("%-4s %zu cases\n", routines[k].c_str(), counts[k]);
    std::printf("%zu cases, %zu differ\n", cases, bad);
    return bad ? 1 : 0;
}

}  // namespace Host::Tools
