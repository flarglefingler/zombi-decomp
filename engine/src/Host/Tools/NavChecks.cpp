// NavChecks: the two checks of zd_nav that need no level.
//
//   edgeGoldenCheck (--edge-golden-check <file>): the geometry kernels of the segment links (Pilot/EdgeLinkBuilder.h
//   and Pilot/Geometry.h) against the words ZOMBI.exe's own code made of the same inputs, case by case, to the bit
//   (the file is tools/pilot_edge_golden.txt, made by tools/pilot_edge_golden.py).
//   nmobCheck (--nmob-delay-check): the NMOB's delayed placement (NavigationModifier::DelayedPlacement): when a
//   moved mobile obstacle is placed again, by the checks' time and error thresholds, and how a reset restarts them.
//
// Specified by docs/formats/nav.md 3.
// Was: nav_edge_check.h / nav_edge_check.cpp, nav_nmob_check.h / nav_nmob_check.cpp.
#include "Tools/NavChecks.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "Gear/Types.h"
#include "Pilot/EdgeLinkBuilder.h"
#include "Pilot/Geometry.h"
#include "NavigationModifier/NavModifier.h"

namespace Host::Tools {

namespace {

using LyN::Pilot::Vec4;

// The golden file writes every float as the hex of its bits
constexpr int kBaseHex = 16;

// A vector is four floats (x y z w): the words of an input are laid out in steps of four
constexpr size_t kVectorWords = 4;

// The magnitude bits of a float (all but the sign)
constexpr u32 kMagnitudeMask = 0x7FFFFFFF;

// The mismatches a run prints before it only counts
constexpr size_t kMaxMismatchesPrinted = 12;

f32 floatOfBits(u32 bits) {
    f32 value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

u32 bitsOfFloat(f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

// The vector of the four words at words[at]
Vec4 readVec4(const std::vector<u32>& words, size_t at) {
    return {floatOfBits(words[at]), floatOfBits(words[at + 1]), floatOfBits(words[at + 2]), floatOfBits(words[at + 3])};
}

// The four words of a vector, appended to `out`
void appendVec4(std::vector<u32>* out, const Vec4& vector) {
    for (f32 component : {vector.x, vector.y, vector.z, vector.w}) out->push_back(bitsOfFloat(component));
}

// a zero's sign is not compared (the exe's SSE code and the engine's can disagree on it)
bool sameWord(u32 left, u32 right) {
    return left == right || ((left & kMagnitudeMask) == 0 && (right & kMagnitudeMask) == 0);
}

}  // namespace

// A line of the file: `<routine> <number of input words> <the words> <number of expected words> <the words>`, all in
// hex. The routines: tri (pointInTriangle), isx (segmentIntersectXY), cls (closestOnSegment), cov (segmentCovers), ovl
// (segmentsOverlap), clip (clipEdges), sat (boxMeetsTriangle), box (segmentBox), tdist (triangleDistanceSq). Prints the mismatches (the first 12),
// a count of cases per routine and the totals.
int edgeGoldenCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::fprintf(stderr, "cannot read %s\n", path);
        return 2;
    }

    std::string line;
    size_t cases = 0;
    size_t mismatches = 0;
    std::vector<std::string> routines;
    std::vector<size_t> caseCounts;
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        std::string name;
        size_t inputCount = 0;
        size_t expectedCount = 0;

        fields >> name >> inputCount;
        std::vector<u32> input(inputCount), expected;
        for (u32& word : input) {
            std::string field;
            fields >> field;
            word = u32(std::strtoul(field.c_str(), nullptr, kBaseHex));
        }

        fields >> expectedCount;
        expected.resize(expectedCount);
        for (u32& word : expected) {
            std::string field;
            fields >> field;
            word = u32(std::strtoul(field.c_str(), nullptr, kBaseHex));
        }

        std::vector<u32> got;
        if (name == "tri") {
            // input: the triangle's three vertices, the point (four words each), the tolerance
            got.push_back(LyN::Pilot::pointInTriangle(
                readVec4(input, 0), readVec4(input, kVectorWords), readVec4(input, 2 * kVectorWords),
                readVec4(input, 3 * kVectorWords), floatOfBits(input[4 * kVectorWords])));
        } else if (name == "isx") {
            // input: the ends of segment AB, the ends of segment CD
            Vec4 crossing;
            const bool crossed = LyN::Pilot::segmentIntersectXY(readVec4(input, 0), readVec4(input, kVectorWords),
                                                                readVec4(input, 2 * kVectorWords),
                                                                readVec4(input, 3 * kVectorWords), &crossing);

            got.push_back(crossed);

            // (the exe leaves the point alone when they don't cross)
            appendVec4(&got, crossed ? crossing : readVec4(expected, 1));
        } else if (name == "cls") {
            // input: the point, the segment's start and end
            Vec4 closest;
            f32 along = 0;
            const f32 distanceSquared = LyN::Pilot::closestOnSegment(
                readVec4(input, 0), readVec4(input, kVectorWords), readVec4(input, 2 * kVectorWords), &closest, &along);

            got.push_back(bitsOfFloat(distanceSquared));
            appendVec4(&got, closest);
            got.push_back(bitsOfFloat(along));
        } else if (name == "cov") {
            // input: the segment's start and end, the point, the count so far, the last point, the length
            u8 count = u8(input[3 * kVectorWords]);
            Vec4 last = readVec4(input, 3 * kVectorWords + 1);
            const bool covers = LyN::Pilot::segmentCovers(readVec4(input, 0), readVec4(input, kVectorWords),
                                                          readVec4(input, 2 * kVectorWords), &count, &last,
                                                          floatOfBits(input[4 * kVectorWords + 1]));

            got.push_back(covers);
            got.push_back(count);
            appendVec4(&got, last);
        } else if (name == "ovl") {
            // input: the segment's start and end, the edge's start and end, the length, the edge's length
            got.push_back(LyN::Pilot::segmentsOverlap(
                readVec4(input, 0), readVec4(input, kVectorWords), readVec4(input, 2 * kVectorWords),
                readVec4(input, 3 * kVectorWords), floatOfBits(input[4 * kVectorWords]),
                floatOfBits(input[4 * kVectorWords + 1])));
        } else if (name == "clip") {
            // input: the segment's start and end, its direction, its length, the triangle's three vertices,
            // the count so far, the two points held
            const Vec4 vertices[3] = {readVec4(input, 3 * kVectorWords + 1), readVec4(input, 4 * kVectorWords + 1),
                                      readVec4(input, 5 * kVectorWords + 1)};
            u8 count = u8(input[6 * kVectorWords + 1]);
            Vec4 points[2] = {readVec4(input, 6 * kVectorWords + 2), readVec4(input, 7 * kVectorWords + 2)};
            const bool clipped = LyN::Pilot::clipEdges(readVec4(input, 0), readVec4(input, kVectorWords),
                                                       readVec4(input, 2 * kVectorWords),
                                                       floatOfBits(input[3 * kVectorWords]), vertices, &count, points);

            got.push_back(clipped);
            got.push_back(count);
            appendVec4(&got, points[0]);
            appendVec4(&got, points[1]);
        } else if (name == "sat") {
            // input: the box (centre, three axes, half extents), the triangle's three corners
            LyN::Pilot::BoxQuery box;
            box.centre = readVec4(input, 0);
            for (int i = 0; i < 3; i++) box.axis[i] = readVec4(input, size_t(kVectorWords + kVectorWords * i));
            box.half = readVec4(input, 4 * kVectorWords);
            got.push_back(LyN::Pilot::boxMeetsTriangle(box, readVec4(input, 5 * kVectorWords),
                                                       readVec4(input, 6 * kVectorWords),
                                                       readVec4(input, 7 * kVectorWords)));
        } else if (name == "tdist") {
            // input: the point, the triangle's three vertices (the third is the base), the flag for a degenerate
            // triangle; the answer is the squared distance (0x407B00)
            got.push_back(bitsOfFloat(LyN::Pilot::triangleDistanceSq(
                readVec4(input, 0), readVec4(input, kVectorWords), readVec4(input, 2 * kVectorWords),
                readVec4(input, 3 * kVectorWords), input[4 * kVectorWords] != 0)));
        } else if (name == "box") {
            // input: the start, the direction, the length, the radius; the answer is the box about the segment
            LyN::Pilot::BoxQuery box;
            LyN::Pilot::segmentBox(readVec4(input, 0), readVec4(input, kVectorWords),
                                   floatOfBits(input[2 * kVectorWords]), floatOfBits(input[2 * kVectorWords + 1]),
                                   &box);
            appendVec4(&got, box.centre);
            for (int i = 0; i < 3; i++) appendVec4(&got, box.axis[i]);
            appendVec4(&got, box.half);
        } else {
            continue;
        }

        cases++;
        bool matches = got.size() == expected.size();
        for (size_t i = 0; matches && i < got.size(); i++) matches = sameWord(got[i], expected[i]);
        size_t routineIndex = 0;
        for (; routineIndex < routines.size(); routineIndex++)
            if (routines[routineIndex] == name) break;
        if (routineIndex == routines.size()) {
            routines.push_back(name);
            caseCounts.push_back(0);
        }

        caseCounts[routineIndex]++;
        if (!matches) {
            mismatches++;
            if (mismatches <= kMaxMismatchesPrinted) {
                std::printf("MISMATCH %s:", name.c_str());
                for (size_t i = 0; i < got.size() && i < expected.size(); i++)
                    if (!sameWord(got[i], expected[i]))
                        std::printf(" [%zu] got %08X want %08X", i, got[i], expected[i]);
                std::printf("\n");
            }
        }
    }

    for (size_t routineIndex = 0; routineIndex < routines.size(); routineIndex++)
        std::printf("%-4s %zu cases\n", routines[routineIndex].c_str(), caseCounts[routineIndex]);
    std::printf("%zu cases, %zu differ\n", cases, mismatches);
    return mismatches ? 1 : 0;
}

// Drives a DelayedPlacement with the tuning of a test NMOB (checks at least 0.125 s apart, an error over 0.5 to
// publish, a placement at least 1 s after the last) through a few moves of its frame and the times they are asked at;
// every step says whether a placement is due (`wanted`).
int nmobCheck() {
    LyN::NavigationModifier::Nmob tuning;
    tuning.minimumDelayToCheck = 0.125f;
    tuning.maxAllowedError = 0.5f;
    tuning.minimumDelayToApply = 1;
    LyN::NavigationModifier::DelayedPlacement placement;
    Gear::Mat4 frame;
    placement.reset(frame);
    auto expect = [&](f32 time, bool wanted) {
        const bool actual = placement.take(frame, time, tuning);
        if (actual != wanted) std::fprintf(stderr, "NMOB at %.3f: placement %d, expected %d\n", time, actual, wanted);
        return actual == wanted;
    };

    frame.at(0, 3) = 1;
    if (!expect(0.125f, false)) return 1;
    frame.at(0, 3) = 0.5f;
    if (!expect(0.25f, false) || !expect(1, false) || !expect(1.25f, true)) return 1;
    std::puts("ok  NMOB check/time/error thresholds are strict; small moves wait for exact placement");

    frame.at(0, 3) = 1.5f;
    if (!expect(1.375f, false) || !expect(1.5f, true)) return 1;
    if (placement.frame().at(0, 3) != 1.5f) return 1;
    std::puts("ok  NMOB error above the threshold publishes the new frame on the next eligible check");

    if (!expect(2.75f, false)) return 1;
    frame.at(0, 3) = 1.75f;
    if (!expect(3, false) || !expect(4, true)) return 1;
    std::puts("ok  an unchanged exact-position check still advances its clock");

    frame.at(0, 0) = -1;
    if (!expect(4.25f, true)) return 1;
    placement.reset(frame);
    frame.at(2, 3) = 2;
    if (!expect(0.125f, false) || !expect(0.25f, true)) return 1;
    std::puts("ok  NMOB checks basis changes too; reinit resets both clocks");

    return 0;
}

}  // namespace Host::Tools
