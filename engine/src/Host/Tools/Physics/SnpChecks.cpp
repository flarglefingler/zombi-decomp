// SnpChecks (source): snpCheck (--snp-check), the sweep-and-prune manager against the exe's own (header:
// SnpChecks.h; the golden's line format: tools/snp_golden.py).

#include "Tools/Physics/SnpChecks.h"

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "SweepAndPrune/Manager.h"

namespace Host::Tools {

namespace {

using namespace LyN::SweepAndPrune;

// The most differences the check prints (the count goes on)
constexpr int kMaxShown = 12;

constexpr u32 kFnvBasis = 0x811C9DC5;
constexpr u32 kFnvPrime = 0x01000193;

f32 asFloat(const std::string& hex) { return std::bit_cast<f32>(u32(std::strtoul(hex.c_str(), nullptr, 16))); }

u32 hashWords(const std::vector<u32>& words) {
    u32 hash = kFnvBasis;
    for (u32 word : words) {
        for (int shift = 0; shift < 32; shift += 8) hash = (hash ^ ((word >> shift) & 0xFF)) * kFnvPrime;
    }

    return hash;
}

// An object of the golden: where it is and where it was
class GoldenObject final : public Anchor {
public:
    Gear::Vec3 position() const override { return current; }
    Gear::Vec3 oldPosition() const override { return before; }

    Gear::Vec3 current;
    Gear::Vec3 before;
};

struct Scenario {
    explicit Scenario(u32 references) : manager(references) {}

    Manager manager;
    std::map<u32, std::unique_ptr<GoldenObject>> objects;
    std::map<u32, Reference*> references;       // by serial
    std::map<const Reference*, u32> serialOf;   // the other way

    u32 serial(const Reference* reference) const {
        const auto found = serialOf.find(reference);
        return found == serialOf.end() ? 0xFFFFFFFF : found->second;
    }
};

Gear::Vec3 readVec3(const std::vector<std::string>& words, size_t at) {
    return {asFloat(words[at]), asFloat(words[at + 1]), asFloat(words[at + 2])};
}

}  // namespace

int snpCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "snp-check: cannot read %s\n", file);
        return 1;
    }

    std::unique_ptr<Scenario> scenario;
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
        if (op == "M") {
            scenario = std::make_unique<Scenario>(u32(std::atoi(words[1].c_str())));
        } else if (!scenario) {
            continue;
        } else if (op == "O") {
            // O obj position(3) old(3)
            auto& object = scenario->objects[u32(std::atoi(words[1].c_str()))];
            if (!object) object = std::make_unique<GoldenObject>();
            object->current = readVec3(words, 2);
            object->before = readVec3(words, 5);
        } else if (op == "A") {
            // A serial obj
            const u32 serial = u32(std::atoi(words[1].c_str()));
            Reference* reference = scenario->manager.referenceMake();
            scenario->manager.anchorSet(*reference, scenario->objects.at(u32(std::atoi(words[2].c_str()))).get());

            // A suspended reference taken again is a new serial's
            const auto taken = scenario->serialOf.find(reference);
            if (taken != scenario->serialOf.end()) scenario->references.erase(taken->second);
            scenario->references[serial] = reference;
            scenario->serialOf[reference] = serial;
        } else if (op == "B") {
            // B serial box(6): the owners' box update (0x6B3CB0's tail)
            Reference* reference = scenario->references.at(u32(std::atoi(words[1].c_str())));
            const Gear::Vec3 low = readVec3(words, 2);
            const Gear::Vec3 high = readVec3(words, 5);
            const f32 box[9] = {0, 0, 0, low.x, low.y, low.z, high.x, high.y, high.z};
            reference->boxSet(box);
            scenario->manager.queueSet(*reference, true);
        } else if (op == "F") {
            scenario->manager.flush();
        } else if (op == "S") {
            scenario->manager.referenceSuspend(*scenario->references.at(u32(std::atoi(words[1].c_str()))));
        } else if (op == "D") {
            const u32 serial = u32(std::atoi(words[1].c_str()));
            Reference* reference = scenario->references.at(serial);
            scenario->manager.referenceDestroy(*reference);
            scenario->serialOf.erase(reference);
            scenario->references.erase(serial);
        } else if (op == "T") {
            // The exe's trim frees the first suspended reference: its serial goes with it
            const auto& suspended = scenario->manager.suspended();
            const Reference* first = suspended.size() > 10 ? suspended.front() : nullptr;
            scenario->manager.trim();
            if (first) {
                const auto found = scenario->serialOf.find(first);
                if (found != scenario->serialOf.end()) {
                    scenario->references.erase(found->second);
                    scenario->serialOf.erase(found);
                }
            }
        } else if (op == "H") {
            const std::vector<u32> dump =
                scenario->manager.dump([&](const Reference* reference) { return scenario->serial(reference); });
            checked++;
            const u32 expected = u32(std::strtoul(words[1].c_str(), nullptr, 16));
            const u32 got = hashWords(dump);
            if (got != expected) {
                char text[96];
                std::snprintf(text, sizeof text, "manager hash %08X, the exe's %08X (%zu words)", got, expected,
                              dump.size());
                report("state", text);
            }
        } else if (op == "Q") {
            // Q serial | serials
            size_t bar = 0;
            while (bar < words.size() && words[bar] != "|") bar++;

            std::vector<u32> expected;
            for (size_t i = bar + 1; i < words.size(); i++) expected.push_back(u32(std::atoi(words[i].c_str())));

            const Reference* reference = scenario->references.at(u32(std::atoi(words[1].c_str())));
            std::vector<u32> got;
            for (const Reference* pair : reference->pairs()) got.push_back(scenario->serial(pair));

            checked++;
            if (got != expected) {
                std::string text = "got";
                for (u32 serial : got) text += " " + std::to_string(serial);
                text += "; the exe's";
                for (u32 serial : expected) text += " " + std::to_string(serial);
                report("pairs", text);
            }
        }
    }

    for (const auto& [kind, count] : differByKind) std::printf("  %s: %d differ\n", kind.c_str(), count);
    std::printf("snp-check: %d checks, %d differ\n", checked, differ);
    return differ == 0 ? 0 : 1;
}

}  // namespace Host::Tools
