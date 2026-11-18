// The sound tool's two golden-data checks (zd_sound; main is in Sound.cpp). Each reads a text file of inputs and of
// the answers that the exe's own functions gave under an x86 emulator, runs our code on the same inputs and compares
// the results (bit for bit; a zone's sphere to a small tolerance).
//
//   --rng-check  rngCheck: SLib's random draws (weighted, multi-player pick, start delay, pitch), the millibel gain
//                and the log10 table, on tools/sound_rng_golden.txt.
//   --kit-check  kitCheck: the sound kits' pieces (so far the random point of an event zone), on the file that
//                tools/sound_kit_golden.py writes.
//
// Specified by docs/formats/sound.md.
// Was: sound.cpp (the --rng-check and --kit-check parts of the old whole source).
#include "Tools/Sound/SoundCommon.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "Gear/Logging/Log.h"
#include "Math/Trmatrix.h"
#include "Sound/SLib/Resources/Set.h"
#include "Zones/Zone.h"

namespace Host::Tools {

namespace {

constexpr int kHexadecimalBase = 16;         // the golden files write floats and words as hex text
constexpr size_t kTableProbeCount = 8;       // a "table" line gives the first 8 values of the random table
constexpr size_t kMismatchLineLength = 160;  // a mismatch is shown cut to this many characters
constexpr size_t kMaxShownMismatches = 10;   // and only the first ten are shown
constexpr u32 kSphereShape = 0;  // a zone's shape 0 is a sphere (radius), the others are boxes (min, max)
constexpr size_t kZoneDataCount = 9;  // centre (3), then the radius or the box minimum (3) and maximum (3)
constexpr int kVectorComponents = 3;  // x, y, z
constexpr f32 kSphereTolerance = 1e-4f;  // the sphere's sinf and cosf are the host's: equal to this, relative

u32 bitsOf(f32 value) { return std::bit_cast<u32>(value); }

f32 floatOf(u32 bits) { return std::bit_cast<f32>(bits); }

}  // namespace

// --rng-check: SLib's draws (Sound/SLib/Resources/Set.h) and gain tables (Sound/SLib/Mixer/Volume.h) on the inputs of
// tools/sound_rng_golden.txt, which the exe's own functions answered under an x86 emulator, with the same
// table and the cursor at the same start: every result and the cursor after it must be the same bits
int rngCheck(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::fprintf(stderr, "rng-check: cannot read %s\n", path.c_str());
        return 2;
    }

    Gear::RandomTable& table = Gear::randomTable();
    std::string line;
    size_t checked = 0;
    size_t failed = 0;
    std::map<std::string, size_t> counts;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind.empty()) continue;
        auto hex = [&]() {
            std::string word;
            words >> word;
            return u32(std::strtoul(word.c_str(), nullptr, kHexadecimalBase));
        };

        auto dec = [&]() {
            i64 value = 0;
            words >> value;
            return value;
        };

        auto bar = [&]() {
            std::string word;
            words >> word;
        };

        bool ok = true;
        if (kind == "table") {
            u32 sum = 0;
            for (f32 value : table.values) sum += bitsOf(value);
            for (size_t i = 0; i < kTableProbeCount; i++) ok &= bitsOf(table.values[i]) == hex();
            ok &= sum == hex();
        } else if (kind == "weighted") {
            table.cursor = u32(dec());
            const u32 from = u32(dec());
            const u32 to = u32(dec());
            const size_t count = size_t(dec());
            std::vector<f32> weights;

            for (size_t i = 0; i < count; i++) weights.push_back(floatOf(hex()));
            bar();
            const i64 expected = dec();
            const u32 cursor = u32(dec());
            const i32 got = LyN::Sound::weightedDraw(weights, from, to, table);

            ok = got == expected && table.cursor == cursor;
        } else if (kind == "pick") {
            table.cursor = u32(dec());
            const size_t count = size_t(dec());
            std::vector<u16> totals;
            for (size_t i = 0; i < count; i++) totals.push_back(u16(dec()));
            bar();
            const i64 expected = dec();
            const u32 cursor = u32(dec());
            const i32 got = LyN::Sound::multiPlayerPick(totals, table);

            ok = got == expected && table.cursor == cursor;
        } else if (kind == "delay") {
            table.cursor = u32(dec());
            dec();  // the descriptor's index in the exe's array
            LyN::Sound::FileDesc file;
            file.delay = floatOf(hex());
            file.deltaDelay = floatOf(hex());
            bar();
            const u32 expected = hex();
            const u32 cursor = u32(dec());
            const f32 got = LyN::Sound::startDelayDraw(file, table);

            ok = bitsOf(got) == expected && table.cursor == cursor;
        } else if (kind == "pitch") {
            table.cursor = u32(dec());
            LyN::Sound::Insert pitch;
            pitch.pitchRatio = floatOf(hex());
            pitch.pitchMax = floatOf(hex());
            pitch.pitchMin = floatOf(hex());
            const f32 last = floatOf(hex());
            bar();
            const u32 expected = hex();
            const u32 cursor = u32(dec());
            const f32 got = LyN::Sound::pitchDraw(pitch, last, table);

            ok = bitsOf(got) == expected && table.cursor == cursor;
        } else if (kind == "mb") {
            const f32 gain = floatOf(hex());
            bar();
            ok = LyN::Sound::linearToMb(gain) == dec();
        } else if (kind == "log10") {
            const f32 x = floatOf(hex());
            bar();
            ok = bitsOf(LyN::Sound::log10Table(x)) == hex();
        } else {
            std::fprintf(stderr, "rng-check: unknown line '%s'\n", kind.c_str());
            return 2;
        }

        checked++;
        counts[kind]++;
        if (!ok) {
            failed++;
            if (failed <= kMaxShownMismatches) {
                std::printf("rng-check MISMATCH: %s\n", line.substr(0, kMismatchLineLength).c_str());
            }
        }
    }

    for (const auto& [kind, count] : counts) std::printf("rng-check %s: %zu\n", kind.c_str(), count);
    std::printf("rng-check: %zu checked, %zu mismatches\n", checked, failed);
    return failed ? 1 : 0;
}

// --kit-check FILE (tools/sound_kit_golden.py): the sound kits' pieces against ZOMBI.exe's own code under an x86
// emulator. zonepoint: the random point of an event zone (0x775940, the localizer mode 1's) from the zone's shape, its
// object's transform block and three draws, the boxes to the bit and the sphere (whose sinf and cosf are the host's) to 1e-5
int kitCheck(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::fprintf(stderr, "kit-check: cannot read %s\n", path.c_str());
        return 2;
    }

    std::string line;
    size_t checked = 0;
    size_t failed = 0;
    std::map<std::string, size_t> counts;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind.empty()) continue;
        auto hex = [&]() {
            std::string word;
            words >> word;
            return u32(std::strtoul(word.c_str(), nullptr, kHexadecimalBase));
        };

        auto bar = [&]() {
            std::string word;
            words >> word;
        };

        bool ok = true;
        if (kind == "zonepoint") {
            u32 shape = 0;
            u32 flags = 0;
            words >> shape >> flags;
            bar();
            LyN::Math::TrMatrix block;
            for (f32& value : block.m) value = floatOf(hex());
            for (f32& value : block.r) value = floatOf(hex());
            block.t = {floatOf(hex()), floatOf(hex()), floatOf(hex())};
            block.flags = hex();
            bar();
            f32 data[kZoneDataCount];
            for (f32& value : data) value = floatOf(hex());
            bar();
            const Gear::Vec3 draw{floatOf(hex()), floatOf(hex()), floatOf(hex())};
            bar();
            const f32 expected[kVectorComponents] = {floatOf(hex()), floatOf(hex()), floatOf(hex())};
            LyN::Zones::Zone zone;
            zone.shape = u8(shape);
            zone.flags = u8(flags);
            zone.center = {data[0], data[1], data[2]};
            if (shape == kSphereShape) {
                zone.radius = data[3];
            } else {
                zone.min = {data[3], data[4], data[5]};
                zone.max = {data[6], data[7], data[8]};
            }

            const Gear::Vec3 got = zone.randomPoint(block, draw);
            const f32 gotComponents[kVectorComponents] = {got.x, got.y, got.z};
            for (int i = 0; i < kVectorComponents; i++) {
                if (shape == kSphereShape) {
                    ok &= std::fabs(gotComponents[i] - expected[i]) <=
                          kSphereTolerance * std::max(1.0f, std::fabs(expected[i]));
                } else {
                    ok &= bitsOf(gotComponents[i]) == bitsOf(expected[i]);
                }
            }

            kind += Gear::format(" shape %u", shape);
        } else {
            std::fprintf(stderr, "kit-check: unknown line '%s'\n", kind.c_str());
            return 2;
        }

        checked++;
        counts[kind]++;
        if (!ok) {
            failed++;
            if (failed <= kMaxShownMismatches) {
                std::printf("kit-check MISMATCH: %s\n", line.substr(0, kMismatchLineLength).c_str());
            }
        }
    }

    for (const auto& [kind, count] : counts) std::printf("kit-check %s: %zu\n", kind.c_str(), count);
    std::printf("kit-check: %zu checked, %zu mismatches\n", checked, failed);
    return failed ? 1 : 0;
}

}  // namespace Host::Tools
