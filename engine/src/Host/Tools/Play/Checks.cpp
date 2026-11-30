// The play tool's two golden checks, both run through `ZOMBI --headless` (docs/player.md).
// aimSnapCheck reads the cases tools/aim_snap_golden.py made from the exe's and the DLL's own code and compares the
// engine's projections (CAM_View3Dto2D, CAM_View2Dto3D) and the gamecode's aim-assist snap vector against them, number
// by number. kitTriggerCensus walks every shipped sound kit (docs/formats/sound.md, Sound kits), decodes its serialized
// triggers and says which class and method each names and whether the gamecode registered that method.
//
// Was: aim_snap_check.cpp, kit_triggers.cpp.
#include "Tools/Play/Checks.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "Abi/Inspection.h"
#include "Camera/View.h"
#include "Rabbids/Math/Matrix.h"
#include "Sound/SnkKit.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::Tools {

namespace {

// The golden file of aimSnapCheck: a line is a kind, the inputs and, after a `|`, the outputs, all as f32 bits in hex
constexpr int kHexadecimalBase = 16;

// A V3 / V2 case: focal (1), view frame (12), point (3) | out (3). The view frame is three axes' rows and the position
constexpr size_t kProjectionInputCount = 1 + 12 + 3;
constexpr size_t kProjectionOutputCount = 3;
constexpr size_t kFocalIndex = 0;
constexpr size_t kViewFrameIndex = 1;
constexpr size_t kFramePositionIndex = 10;  // the frame's position, the last three of its twelve
constexpr size_t kProjectionPointIndex = 13;

// A SN case: focal (1), view frame (12), object frame (12), point (2), offsets (2), 4 bones x (id, factor, x, y, z) |
// yaw, pitch
constexpr size_t kSnapBoneCount = 4;
constexpr size_t kSnapBoneValueCount = 5;
constexpr size_t kSnapInputCount = 1 + 12 + 12 + 2 + 2 + kSnapBoneCount * kSnapBoneValueCount;
constexpr size_t kSnapOutputCount = 2;
constexpr size_t kObjectFrameIndex = 13;
constexpr size_t kSnapPointIndex = 25;
constexpr size_t kSnapOffsetsIndex = 27;
constexpr size_t kSnapBonesIndex = 29;

// An object frame is twelve floats: m[0..2] X, m[4..6] Y, m[8..10] Z, m[12..14] the position (a Mat4's rows hold four)
constexpr int kMatrixRowStride = 4;
constexpr int kFrameRowStride = 3;
constexpr int kMatrixPositionIndex = 12;
constexpr int kFramePositionOffset = 9;

// A TA case: angle (1), axis (3), frame (16 elements of a Mat4) | the turned frame (16). The 4th element of each of the
// rows isn't written by the DLL (0x103000A0), so those four aren't compared
constexpr size_t kTurnInputCount = 1 + 3 + 16;
constexpr size_t kTurnOutputCount = 16;
constexpr size_t kTurnAngleIndex = 0;
constexpr size_t kTurnAxisIndex = 1;
constexpr size_t kTurnFrameIndex = 4;
constexpr int kMatrixElementCount = 16;
constexpr int kMatrixRowSize = 4;

// The projections agree within this relative error (a few units in the last place), the snap's angles within 1e-5 rad
constexpr f64 kProjectionTolerance = 3e-6;
constexpr f64 kSnapTolerance = 1e-5;

// The error of two floats of which only one is finite
constexpr f64 kUnboundedError = 1e30;

// The first this many differing cases of each kind are printed
constexpr size_t kDifferencesPrinted = 5;

// The line a differing case is described by
constexpr size_t kDescriptionSize = 200;

// The census keeps this many example kits for each method
constexpr size_t kExamplesPerMethod = 3;

// A sound kit is a `.skm` file of the library
constexpr const char* kSoundKitExtension = ".skm";
constexpr size_t kSoundKitExtensionLength = 4;

// The four triggers of a sound kit, by slot (SoundKit::triggers)
constexpr int kSlotPlayTest = 0;
constexpr int kSlotPlayExec = 1;
constexpr int kSlotStopTest = 2;
constexpr int kSlotStopExec = 3;

// The numbers of a line, split at its `|`: the inputs and the exe's / DLL's outputs, as f32 bits
struct Case {
    std::string kind;
    std::vector<u32> in;
    std::vector<u32> out;
};

f32 floatOf(u32 bits) { return std::bit_cast<f32>(bits); }

std::vector<Case> readCases(const std::string& path) {
    std::vector<Case> cases;
    std::ifstream file(path);
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream words(line);
        Case testCase;
        words >> testCase.kind;

        std::string word;
        bool afterBar = false;
        while (words >> word) {
            if (word == "|") {
                afterBar = true;
                continue;
            }

            (afterBar ? testCase.out : testCase.in).push_back(u32(std::stoul(word, nullptr, kHexadecimalBase)));
        }

        cases.push_back(std::move(testCase));
    }

    return cases;
}

// An object frame: three axes' rows and the position, the way the gamecode's matrices hold them (m[0..2] X,
// m[4..6] Y, m[8..10] Z, m[12..14] the position)
Gear::Mat4 frameOf(const u32* bits) {
    Gear::Mat4 matrix = Gear::Mat4::identity();
    for (int row = 0; row < 3; row++)
        for (int i = 0; i < 3; i++) matrix.m[row * kMatrixRowStride + i] = floatOf(bits[row * kFrameRowStride + i]);
    for (int i = 0; i < 3; i++) matrix.m[kMatrixPositionIndex + i] = floatOf(bits[kFramePositionOffset + i]);

    return matrix;
}

void setView(f32 focal, const Gear::Mat4& frame) {
    LyN::Camera::View* view = LyN::Camera::viewMutable(0);
    view->matrix = frame;
    view->focal = focal;
    view->hasCamera = true;
}

// The difference of two floats relative to the larger of them and `floorValue` (huge when only one is finite)
f64 relativeError(f32 a, f32 b, f64 floorValue) {
    if (a == b) return 0.0;
    if (!std::isfinite(a) || !std::isfinite(b)) return kUnboundedError;
    return std::fabs(f64(a) - f64(b)) / std::max(floorValue, std::max(std::fabs(f64(a)), std::fabs(f64(b))));
}

struct Tally {
    const char* name;
    size_t caseCount = 0;
    size_t exactCount = 0;
    size_t badCount = 0;
    f64 worst = 0;

    void add(f64 worstOfCase, f64 tolerance, const std::string& what) {
        caseCount++;
        if (worstOfCase == 0.0) exactCount++;
        worst = std::max(worst, worstOfCase);
        if (worstOfCase > tolerance) {
            if (badCount++ < kDifferencesPrinted)
                std::printf("aim-snap %s differs by %.2e: %s\n", name, worstOfCase, what.c_str());
        }
    }

    void print() const {
        std::printf("aim-snap %s: %zu cases, %zu bit-identical, %zu outside tolerance, worst %.0e\n", name, caseCount,
                    exactCount, badCount, worst > 0 ? std::pow(10.0, std::ceil(std::log10(worst))) : 0.0);
    }
};

}  // namespace

int aimSnapCheck(PlayerSession& session, const std::string& goldenFile) {
    const std::vector<Case> cases = readCases(goldenFile);
    if (cases.empty()) {
        std::fprintf(stderr, "--check-aim-snap: no cases in %s\n", goldenFile.c_str());
        return 2;
    }

    Tally to2D{"CAM_View3Dto2D"};
    Tally to3D{"CAM_View2Dto3D"};
    Tally snap{"snap vector"};
    Tally turn{"turn about an axis (0x103000A0)"};

    for (const Case& testCase : cases) {
        if (testCase.kind == "V3" || testCase.kind == "V2") {
            // focal, frame (12), point (3) | out (3)
            if (testCase.in.size() != kProjectionInputCount || testCase.out.size() != kProjectionOutputCount) continue;

            setView(floatOf(testCase.in[kFocalIndex]), frameOf(&testCase.in[kViewFrameIndex]));
            const Gear::Vec3 input{floatOf(testCase.in[kProjectionPointIndex]),
                                   floatOf(testCase.in[kProjectionPointIndex + 1]),
                                   floatOf(testCase.in[kProjectionPointIndex + 2])};
            Gear::Vec3 output;

            (testCase.kind == "V3" ? LyN::Camera::CAM_View3Dto2D : LyN::Camera::CAM_View2Dto3D)(0, &input, &output);

            const f32 got[3] = {output.x, output.y, output.z};
            f64 worst = 0;

            // A world point is the eye plus terms as large as the screen point's distance: a unit in the last place of
            // the scale (the tangent) is that much of the eye's size
            const f64 scaleFloor = testCase.kind == "V2"
                                       ? 1.0 + std::max({std::fabs(floatOf(testCase.in[kFramePositionIndex])),
                                                         std::fabs(floatOf(testCase.in[kFramePositionIndex + 1])),
                                                         std::fabs(floatOf(testCase.in[kFramePositionIndex + 2]))})
                                       : 1.0;

            for (int i = 0; i < 3; i++)
                worst = std::max(worst, relativeError(got[i], floatOf(testCase.out[i]), scaleFloor));

            // The 2^31 an off-screen point gets is the same number in both
            char description[kDescriptionSize];
            std::snprintf(description, sizeof description, "%s got %g %g %g want %g %g %g (focal %g)",
                          testCase.kind.c_str(), got[0], got[1], got[2], floatOf(testCase.out[0]),
                          floatOf(testCase.out[1]), floatOf(testCase.out[2]), floatOf(testCase.in[kFocalIndex]));
            (testCase.kind == "V3" ? to2D : to3D).add(worst, kProjectionTolerance, description);
        } else if (testCase.kind == "SN") {
            // focal, view frame (12), object frame (12), point (2), offsets (2), 4 x (id, factor, x, y, z) | yaw, pitch
            if (testCase.in.size() != kSnapInputCount || testCase.out.size() != kSnapOutputCount) continue;

            setView(floatOf(testCase.in[kFocalIndex]), frameOf(&testCase.in[kViewFrameIndex]));
            AimSnapCase snapCase;
            snapCase.view = 0;
            snapCase.frame = frameOf(&testCase.in[kObjectFrameIndex]);
            snapCase.point[0] = floatOf(testCase.in[kSnapPointIndex]);
            snapCase.point[1] = floatOf(testCase.in[kSnapPointIndex + 1]);
            snapCase.offsets[0] = floatOf(testCase.in[kSnapOffsetsIndex]);
            snapCase.offsets[1] = floatOf(testCase.in[kSnapOffsetsIndex + 1]);
            for (size_t k = 0; k < kSnapBoneCount; k++) {
                const u32* boneValues = &testCase.in[kSnapBonesIndex + k * kSnapBoneValueCount];
                snapCase.boneId[k] = boneValues[0];
                snapCase.boneFactor[k] = floatOf(boneValues[1]);
                snapCase.bonePosition[k] = {floatOf(boneValues[2]), floatOf(boneValues[3]), floatOf(boneValues[4])};
            }

            f32 output[2];
            session.aimSnapVector(snapCase, output);

            // Angles, within 1e-5 rad of each other (absolute: the pitch is 0 for a case that didn't clamp)
            f64 worst = 0;
            for (int i = 0; i < 2; i++) {
                const f32 want = floatOf(testCase.out[i]);
                if (std::isnan(output[i]) && std::isnan(want)) continue;
                worst =
                    std::max(worst, std::isfinite(output[i]) && std::isfinite(want) ? f64(std::fabs(output[i] - want))
                                                                                    : kUnboundedError);
            }

            char description[kDescriptionSize];
            std::snprintf(description, sizeof description, "got %g %g want %g %g (point %g %g, case line %zu)",
                          output[0], output[1], floatOf(testCase.out[0]), floatOf(testCase.out[1]), snapCase.point[0],
                          snapCase.point[1], size_t(&testCase - cases.data()) + 1);
            snap.add(worst, kSnapTolerance, description);
        } else if (testCase.kind == "TA") {
            // angle, axis (3), frame (16) | the frame turned (16): the gamecode's turnAbout against the DLL's own, bit for bit
            if (testCase.in.size() != kTurnInputCount || testCase.out.size() != kTurnOutputCount) continue;

            Gear::Mat4 frame;
            for (int i = 0; i < kMatrixElementCount; i++)
                frame.m[i] = floatOf(testCase.in[kTurnFrameIndex + size_t(i)]);

            const Gear::Vec3 axis{floatOf(testCase.in[kTurnAxisIndex]), floatOf(testCase.in[kTurnAxisIndex + 1]),
                                  floatOf(testCase.in[kTurnAxisIndex + 2])};
            const Gear::Mat4 turned = Rabbids::turnAbout(frame, floatOf(testCase.in[kTurnAngleIndex]), axis);

            f64 worst = 0;
            for (int i = 0; i < kMatrixElementCount; i++) {
                if (i % kMatrixRowSize == kMatrixRowSize - 1) continue;

                if (std::bit_cast<u32>(turned.m[i]) != testCase.out[size_t(i)]) worst = kUnboundedError;
            }

            char description[kDescriptionSize];
            std::snprintf(description, sizeof description, "angle %g axis %g %g %g (case line %zu)",
                          floatOf(testCase.in[kTurnAngleIndex]), axis.x, axis.y, axis.z,
                          size_t(&testCase - cases.data()) + 1);
            turn.add(worst, 0.0, description);
        }
    }

    to2D.print();
    to3D.print();
    snap.print();
    turn.print();
    return to2D.badCount + to3D.badCount + snap.badCount + turn.badCount == 0 ? 0 : 1;
}

int kitTriggerCensus(const LyN::BigFile::Library& library, PlayerSession& session) {
    const LyN::AiNative::ClassRegistrator& classes = session.objects().classes();

    // What the kits name for one (class, method) pair: the triggers, the kits and a few examples
    struct Row {
        u32 stocks = 0;
        std::set<u32> kits;
        u32 slots[LyN::Sound::SoundKit::kTriggerCount] = {};
        std::vector<std::string> examples;
    };

    std::map<std::pair<u32, u32>, Row> rows;
    u32 kitCount = 0;
    u32 withTriggers = 0;
    u32 stocks = 0;
    u32 unreadable = 0;
    const char* slotName[LyN::Sound::SoundKit::kTriggerCount] = {"play test", "play exec", "stop test", "stop exec"};

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kSoundKitExtensionLength ||
                entry.name.substr(entry.name.size() - kSoundKitExtensionLength) != kSoundKitExtension)
                continue;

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

            bool hasTriggers = false;
            for (int slot = 0; slot < LyN::Sound::SoundKit::kTriggerCount; slot++) {
                const LyN::Sound::SoundKit::TriggerStock& stock = kit.triggers[slot];
                if (stock.bytes.empty()) continue;

                hasTriggers = true;
                const reflx::Resource resource{stock.bytes.data(), stock.bytes.size(), stock.refs.data(),
                                               stock.refs.size()};
                const auto trigger = classes.triggerStock(resource);

                if (!trigger) {
                    unreadable++;
                    continue;
                }

                stocks++;
                u32 classHash = 0;
                u32 methodHash = 0;
                trigger->describe(classHash, methodHash);

                Row& row = rows[{classHash, methodHash}];
                row.stocks++;
                row.slots[slot]++;
                if (row.kits.insert(entry.key).second && row.examples.size() < kExamplesPerMethod)
                    row.examples.push_back(entry.name + " (" + slotName[slot] + ")");
            }

            withTriggers += hasTriggers;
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
        std::printf("(play test %u, play exec %u, stop test %u, stop exec %u)", row.slots[kSlotPlayTest],
                    row.slots[kSlotPlayExec], row.slots[kSlotStopTest], row.slots[kSlotStopExec]);
        for (const std::string& example : row.examples) std::printf(" [%s]", example.c_str());
        std::printf("\n");
        missing += method == nullptr;
    }

    std::printf("%zu distinct methods, %d unregistered\n", rows.size(), missing);
    return missing ? 1 : 0;
}

}  // namespace Host::Tools
