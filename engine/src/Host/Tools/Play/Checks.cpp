#include "Tools/Play/Checks.h"


#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "Abi/Inspection.h"
#include "Camera/View.h"
#include "Tools/Play/PlayerSession.h"
#include "Sound/SnkKit.h"

// Checks (source): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   aim_snap_check.cpp            (no class of its own)
//   kit_triggers.cpp              (no class of its own)

namespace Host::Tools {

namespace {

// The numbers of a line, split at its `|`: the inputs and the exe's / DLL's outputs, as f32 bits
struct Case {
    std::string kind;
    std::vector<u32> in;
    std::vector<u32> out;
};

f32 f(u32 bits) { return std::bit_cast<f32>(bits); }

std::vector<Case> read(const std::string& path) {
    std::vector<Case> cases;
    std::ifstream file(path);
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream words(line);
        Case c;
        words >> c.kind;
        std::string word;
        bool after = false;
        while (words >> word) {
            if (word == "|") {
                after = true;
                continue;
            }

            (after ? c.out : c.in).push_back(u32(std::stoul(word, nullptr, 16)));
        }

        cases.push_back(std::move(c));
    }

    return cases;
}

// An object frame: three axes' rows and the position, the way the gamecode's matrices hold them (m[0..2] X,
// m[4..6] Y, m[8..10] Z, m[12..14] the position)
Gear::Mat4 frameOf(const u32* bits) {
    Gear::Mat4 m = Gear::Mat4::identity();
    for (int row = 0; row < 3; row++)
        for (int i = 0; i < 3; i++) m.m[row * 4 + i] = f(bits[row * 3 + i]);
    for (int i = 0; i < 3; i++) m.m[12 + i] = f(bits[9 + i]);

    return m;
}

void viewSet(f32 focal, const Gear::Mat4& frame) {
    LyN::Camera::View* v = LyN::Camera::viewMutable(0);
    v->matrix = frame;
    v->focal = focal;
    v->hasCamera = true;
}

// The difference of two floats relative to the larger of them and `floor` (huge when only one is finite)
f64 error(f32 a, f32 b, f64 floor) {
    if (a == b) return 0.0;
    if (!std::isfinite(a) || !std::isfinite(b)) return 1e30;
    return std::fabs(f64(a) - f64(b)) / std::max(floor, std::max(std::fabs(f64(a)), std::fabs(f64(b))));
}

struct Tally {
    const char* name;
    size_t cases = 0, exact = 0, bad = 0;
    f64 worst = 0;
    void add(f64 worstOfCase, f64 tolerance, const std::string& what) {
        cases++;
        if (worstOfCase == 0.0) exact++;
        worst = std::max(worst, worstOfCase);
        if (worstOfCase > tolerance) {
            if (bad++ < 5) std::printf("aim-snap %s differs by %.2e: %s\n", name, worstOfCase, what.c_str());
        }
    }

    void print() const {
        std::printf("aim-snap %s: %zu cases, %zu bit-identical, %zu outside tolerance, worst %.0e\n", name, cases,
                    exact, bad, worst > 0 ? std::pow(10.0, std::ceil(std::log10(worst))) : 0.0);
    }
};

}  // namespace

int aimSnapCheck(PlayerSession& session, const std::string& goldenFile) {
    const std::vector<Case> cases = read(goldenFile);
    if (cases.empty()) {
        std::fprintf(stderr, "--check-aim-snap: no cases in %s\n", goldenFile.c_str());
        return 2;
    }

    Tally to2D{"CAM_View3Dto2D"}, to3D{"CAM_View2Dto3D"}, snap{"snap vector"};
    for (const Case& c : cases) {
        if (c.kind == "V3" || c.kind == "V2") {
            // focal, frame (12), point (3) | out (3)
            if (c.in.size() != 16 || c.out.size() != 3) continue;
            viewSet(f(c.in[0]), frameOf(&c.in[1]));
            const Gear::Vec3 in{f(c.in[13]), f(c.in[14]), f(c.in[15])};
            Gear::Vec3 out;
            (c.kind == "V3" ? LyN::Camera::CAM_View3Dto2D : LyN::Camera::CAM_View2Dto3D)(0, &in, &out);
            const f32 got[3] = {out.x, out.y, out.z};
            f64 worst = 0;

            // A world point is the eye plus terms as large as the screen point's distance: a unit in the last place of
            // the scale (the tangent) is that much of the eye's size
            const f64 floor =
                c.kind == "V2"
                    ? 1.0 + std::max({std::fabs(f(c.in[10])), std::fabs(f(c.in[11])), std::fabs(f(c.in[12]))})
                    : 1.0;

            for (int i = 0; i < 3; i++) worst = std::max(worst, error(got[i], f(c.out[i]), floor));

            // The 2^31 an off-screen point gets is the same number in both
            char what[200];
            std::snprintf(what, sizeof what, "%s got %g %g %g want %g %g %g (focal %g)", c.kind.c_str(), got[0], got[1],
                          got[2], f(c.out[0]), f(c.out[1]), f(c.out[2]), f(c.in[0]));
            (c.kind == "V3" ? to2D : to3D).add(worst, 3e-6, what);
        } else if (c.kind == "SN") {
            // focal, view frame (12), object frame (12), point (2), offsets (2), 4 x (id, factor, x, y, z) | yaw, pitch
            if (c.in.size() != 1 + 12 + 12 + 2 + 2 + 20 || c.out.size() != 2) continue;
            viewSet(f(c.in[0]), frameOf(&c.in[1]));
            AimSnapCase a;
            a.view = 0;
            a.frame = frameOf(&c.in[13]);
            a.point[0] = f(c.in[25]);
            a.point[1] = f(c.in[26]);
            a.offsets[0] = f(c.in[27]);
            a.offsets[1] = f(c.in[28]);
            for (size_t k = 0; k < 4; k++) {
                const u32* b = &c.in[29 + k * 5];
                a.boneId[k] = b[0];
                a.boneFactor[k] = f(b[1]);
                a.bonePosition[k] = {f(b[2]), f(b[3]), f(b[4])};
            }

            f32 out[2];
            session.aimSnapVector(a, out);

            // Angles, within 1e-5 rad of each other (absolute: the pitch is 0 for a case that didn't clamp)
            f64 worst = 0;
            for (int i = 0; i < 2; i++) {
                const f32 want = f(c.out[i]);
                if (std::isnan(out[i]) && std::isnan(want)) continue;
                worst = std::max(worst,
                                 std::isfinite(out[i]) && std::isfinite(want) ? f64(std::fabs(out[i] - want)) : 1e30);
            }

            char what[200];
            std::snprintf(what, sizeof what, "got %g %g want %g %g (point %g %g, case line %zu)", out[0], out[1],
                          f(c.out[0]), f(c.out[1]), a.point[0], a.point[1], size_t(&c - cases.data()) + 1);
            snap.add(worst, 1e-5, what);
        }
    }

    to2D.print();
    to3D.print();
    snap.print();
    return to2D.bad + to3D.bad + snap.bad == 0 ? 0 : 1;
}

int kitTriggerCensus(const LyN::BigFile::Library& library, PlayerSession& session) {
    const LyN::AiNative::ClassRegistrator& classes = session.objects().classes();
    struct Row {
        u32 stocks = 0;
        std::set<u32> kits;
        u32 slots[LyN::Sound::SoundKit::kTriggerCount] = {};
        std::vector<std::string> examples;
    };

    std::map<std::pair<u32, u32>, Row> rows;
    u32 kitCount = 0, withTriggers = 0, stocks = 0, unreadable = 0;
    const char* slotName[LyN::Sound::SoundKit::kTriggerCount] = {"play test", "play exec", "stop test", "stop exec"};

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < 4 || entry.name.substr(entry.name.size() - 4) != ".skm") continue;
            const auto bytes = library.read(entry.key);
            if (!bytes) continue;
            kitCount++;
            LyN::Sound::SoundKit kit;
            try {
                kit = LyN::Sound::parseSoundKit(LyN::Resource::Resource(*bytes));
            } catch (const std::exception&) {
                unreadable++;
                continue;
            }

            bool any = false;
            for (int slot = 0; slot < LyN::Sound::SoundKit::kTriggerCount; slot++) {
                const LyN::Sound::SoundKit::TriggerStock& stock = kit.triggers[slot];
                if (stock.bytes.empty()) continue;
                any = true;
                const reflx::Resource resource{stock.bytes.data(), stock.bytes.size(), stock.refs.data(),
                                               stock.refs.size()};
                const auto trigger = classes.triggerStock(resource);

                if (!trigger) {
                    unreadable++;
                    continue;
                }

                stocks++;
                u32 classHash = 0, methodHash = 0;
                trigger->describe(classHash, methodHash);
                Row& row = rows[{classHash, methodHash}];
                row.stocks++;
                row.slots[slot]++;
                if (row.kits.insert(entry.key).second && row.examples.size() < 3)
                    row.examples.push_back(entry.name + " (" + slotName[slot] + ")");
            }

            withTriggers += any;
        }
    }

    std::printf("%u sound kits, %u with serialized triggers, %u triggers (%u unreadable)\n", kitCount, withTriggers,
                stocks, unreadable);
    int missing = 0;
    for (const auto& [key, row] : rows) {
        const reflx::Method* method = classes.method(key.first, key.second);
        const std::string* className = classes.className(key.first);
        std::printf("%s class %08X %s method %08X %s: %u triggers in %zu kits ",
                    method ? "registered  " : "UNREGISTERED", key.first, className ? className->c_str() : "?",
                    key.second, method && method->name ? method->name : "?", row.stocks, row.kits.size());
        std::printf("(play test %u, play exec %u, stop test %u, stop exec %u)", row.slots[0], row.slots[1],
                    row.slots[2], row.slots[3]);
        for (const std::string& example : row.examples) std::printf(" [%s]", example.c_str());
        std::printf("\n");
        missing += method == nullptr;
    }

    std::printf("%zu distinct methods, %d unregistered\n", rows.size(), missing);
    return missing ? 1 : 0;
}

}  // namespace Host::Tools
