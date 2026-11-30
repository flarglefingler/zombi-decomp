// MotionTreeChecks (source): motionTreeCheck (--motion-tree-check), the broadphase's k-d tree against the exe's own
// (header: MotionTreeChecks.h; the golden's line format: tools/motion_tree_golden.py).

#include "Tools/Physics/MotionTreeChecks.h"

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/KdTree.h"

namespace Host::Tools {

namespace {

using namespace LyN::MotionLibrary;

// The most differences the check prints (the count goes on)
constexpr int kMaxShown = 12;

constexpr u32 kFnvBasis = 0x811C9DC5;
constexpr u32 kFnvPrime = 0x01000193;

f32 asFloat(const std::string& hex) { return std::bit_cast<f32>(u32(std::strtoul(hex.c_str(), nullptr, 16))); }
u32 asBits(const std::string& hex) { return u32(std::strtoul(hex.c_str(), nullptr, 16)); }

u32 hashWords(const std::vector<u32>& words) {
    u32 hash = kFnvBasis;
    for (u32 word : words) {
        for (int shift = 0; shift < 32; shift += 8) hash = (hash ^ ((word >> shift) & 0xFF)) * kFnvPrime;
    }

    return hash;
}

struct Scenario {
    KdTree tree;
    std::map<u32, std::unique_ptr<Body>> bodies;
    std::vector<std::unique_ptr<Body>> gone;  // the proxies that left (their serials stay out of the maps)
};

Aabb readBox(const std::vector<std::string>& words, size_t at) {
    return {{asFloat(words[at]), asFloat(words[at + 1]), asFloat(words[at + 2])},
            {asFloat(words[at + 3]), asFloat(words[at + 4]), asFloat(words[at + 5])}};
}

// The serials after the line's "|", as the walk gave them
std::vector<u32> serialsOf(const std::vector<Body*>& found) {
    std::vector<u32> serials;
    for (const Body* body : found) serials.push_back(body->proxy.serial);
    return serials;
}

}  // namespace

int motionTreeCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "motion-tree-check: cannot read %s\n", file);
        return 1;
    }

    std::unique_ptr<Scenario> scenario;
    KdTree::Counts total;
    int lineNumber = 0;
    int checked = 0;
    int differ = 0;
    std::string line;

    std::map<std::string, int> differByKind;
    auto report = [&](const char* what, const std::string& detail) {
        differByKind[what]++;
        if (differ++ < kMaxShown) std::printf("line %d (%s) differs: %s\n", lineNumber, what, detail.c_str());
    };

    while (std::getline(in, line)) {
        lineNumber++;
        std::istringstream stream(line);
        std::vector<std::string> words;
        for (std::string word; stream >> word;) words.push_back(word);
        if (words.empty()) continue;

        const std::string& op = words[0];
        if (op == "T") {
            if (scenario) {
                const KdTree::Counts& counts = scenario->tree.counts();
                total.splits += counts.splits, total.collapses += counts.collapses, total.rotations += counts.rotations;
                total.moves += counts.moves;
            }

            scenario = std::make_unique<Scenario>();
        } else if (!scenario) {
            continue;
        } else if (op == "A") {
            // A serial kind flags state qlo qhi group(2) rules(2) lgroup lrules box(6)
            const u32 serial = u32(std::atoi(words[1].c_str()));
            const u16 kind = u16(std::strtoul(words[2].c_str(), nullptr, 16));
            auto body = std::make_unique<Body>(kind & Proxy::kMovableBit ? Body::kRigid : Body::kStatic);
            Proxy& proxy = body->proxy;
            proxy.kind = kind;
            proxy.flags = u8(std::strtoul(words[3].c_str(), nullptr, 16));
            proxy.state = u8(std::strtoul(words[4].c_str(), nullptr, 16));
            proxy.queryFlags = u64(asBits(words[6])) << 32 | asBits(words[5]);
            proxy.group = u64(asBits(words[8])) << 32 | asBits(words[7]);
            proxy.rules = u64(asBits(words[10])) << 32 | asBits(words[9]);
            proxy.localGroup = asBits(words[11]);
            proxy.localRules = asBits(words[12]);
            proxy.serial = serial;
            proxy.aabb = readBox(words, 13);
            scenario->tree.add(*body);
            scenario->bodies[serial] = std::move(body);
        } else if (op == "M") {
            // M serial step box(6)
            Body& body = *scenario->bodies.at(u32(std::atoi(words[1].c_str())));
            body.proxy.aabb = readBox(words, 3);
            if (!body.proxy.movable()) body.proxy.movedStep = u32(std::atoi(words[2].c_str()));

            scenario->tree.moved(!body.proxy.movable());
        } else if (op == "R") {
            const u32 serial = u32(std::atoi(words[1].c_str()));
            scenario->tree.remove(*scenario->bodies.at(serial));
            scenario->gone.push_back(std::move(scenario->bodies.at(serial)));
            scenario->bodies.erase(serial);
        } else if (op == "U") {
            scenario->tree.update(u32(std::atoi(words[1].c_str())));
            std::vector<u32> dump;
            scenario->tree.dump(dump);
            checked++;
            const u32 expected = asBits(words[2]);
            const u32 got = hashWords(dump);
            if (got != expected) {
                char text[96];
                std::snprintf(text, sizeof text, "tree hash %08X, the exe's %08X (%zu words)", got, expected,
                              dump.size());
                report("update", text);
            }
        } else if (op == "B" || op == "S") {
            KdFilter filter;
            std::vector<Body*> found;
            size_t bar = 0;
            while (bar < words.size() && words[bar] != "|") bar++;

            std::vector<u32> expected;
            for (size_t i = bar + 1; i < words.size(); i++) expected.push_back(u32(std::atoi(words[i].c_str())));

            if (op == "B") {
                filter.flags = u32(std::strtoul(words[7].c_str(), nullptr, 16));
                filter.any = u64(asBits(words[9])) << 32 | asBits(words[8]);
                scenario->tree.walkBox(readBox(words, 1), filter, found);
            } else {
                // S origin(3) direction(3) length extentsMin(3) extentsMax(3) flags any_lo any_hi
                const Vec3 origin{asFloat(words[1]), asFloat(words[2]), asFloat(words[3])};
                const Vec3 direction{asFloat(words[4]), asFloat(words[5]), asFloat(words[6])};
                const f32 length = asFloat(words[7]);
                const Vec3 extentsMin{asFloat(words[8]), asFloat(words[9]), asFloat(words[10])};
                const Vec3 extentsMax{asFloat(words[11]), asFloat(words[12]), asFloat(words[13])};
                filter.flags = u32(std::strtoul(words[14].c_str(), nullptr, 16));
                filter.any = u64(asBits(words[16])) << 32 | asBits(words[15]);
                scenario->tree.walkSegment(origin, direction, length, filter, extentsMin, extentsMax, found);
            }

            checked++;
            const std::vector<u32> got = serialsOf(found);
            if (got != expected) {
                std::string text = "got";
                for (u32 serial : got) text += " " + std::to_string(serial);
                text += "; the exe's";
                for (u32 serial : expected) text += " " + std::to_string(serial);
                report(op == "B" ? "box walk" : "segment walk", text);
            }
        }
    }

    if (scenario) {
        const KdTree::Counts& counts = scenario->tree.counts();
        total.splits += counts.splits, total.collapses += counts.collapses, total.rotations += counts.rotations;
        total.moves += counts.moves;
    }

    std::printf("  tree changes: %u splits, %u collapses, %u rotations, %u item moves\n", total.splits, total.collapses,
                total.rotations, total.moves);
    for (const auto& [kind, count] : differByKind) std::printf("  %s: %d differ\n", kind.c_str(), count);
    std::printf("motion-tree-check: %d checks, %d differ\n", checked, differ);
    return differ == 0 ? 0 : 1;
}

}  // namespace Host::Tools
