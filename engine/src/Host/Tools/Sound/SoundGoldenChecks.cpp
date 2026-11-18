#include "Tools/Sound/SoundCommon.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "Gear/Logging/Fatal.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "Sound/SLib/Resources/ChainSource.h"
#include "Sound/SLib/Mixer/AuxBus.h"
#include "Sound/SnkKit.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SoundWorld.h"
#include "Sound/SLib/System/PropagationWorld.h"
#include "Tools/Sound/SoundMixerChecks.h"
#include "Tools/Sound/SoundVoiceChecks.h"
#include "Sound/SnlModifier.h"
#include "World/WorldGroup.h"
#include "Math/Trmatrix.h"
#include "Zones/Zone.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Tools {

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
    auto bitsOf = [](f32 f) { return std::bit_cast<u32>(f); };
    auto floatOf = [](u32 b) { return std::bit_cast<f32>(b); };
    std::string line;
    size_t checked = 0, failed = 0;
    std::map<std::string, size_t> counts;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind.empty()) continue;
        auto hex = [&]() {
            std::string w;
            words >> w;
            return u32(std::strtoul(w.c_str(), nullptr, 16));
        };

        auto dec = [&]() {
            i64 v = 0;
            words >> v;
            return v;
        };

        auto bar = [&]() {
            std::string w;
            words >> w;
        };

        bool ok = true;
        if (kind == "table") {
            u32 sum = 0;
            for (f32 v : table.values) sum += bitsOf(v);
            for (size_t i = 0; i < 8; i++) ok &= bitsOf(table.values[i]) == hex();
            ok &= sum == hex();
        } else if (kind == "weighted") {
            table.cursor = u32(dec());
            const u32 from = u32(dec()), to = u32(dec());
            const size_t n = size_t(dec());
            std::vector<f32> weights;

            for (size_t i = 0; i < n; i++) weights.push_back(floatOf(hex()));
            bar();
            const i64 expected = dec();
            const u32 cursor = u32(dec());
            const i32 got = LyN::Sound::weightedDraw(weights, from, to, table);

            ok = got == expected && table.cursor == cursor;
        } else if (kind == "pick") {
            table.cursor = u32(dec());
            const size_t n = size_t(dec());
            std::vector<u16> totals;
            for (size_t i = 0; i < n; i++) totals.push_back(u16(dec()));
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
            if (failed <= 10) std::printf("rng-check MISMATCH: %s\n", line.substr(0, 160).c_str());
        }
    }

    for (const auto& [kind, n] : counts) std::printf("rng-check %s: %zu\n", kind.c_str(), n);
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

    auto bitsOf = [](f32 f) { return std::bit_cast<u32>(f); };
    auto floatOf = [](u32 b) { return std::bit_cast<f32>(b); };
    std::string line;
    size_t checked = 0, failed = 0;
    std::map<std::string, size_t> counts;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind.empty()) continue;
        auto hex = [&]() {
            std::string w;
            words >> w;
            return u32(std::strtoul(w.c_str(), nullptr, 16));
        };

        auto bar = [&]() {
            std::string w;
            words >> w;
        };

        bool ok = true;
        if (kind == "zonepoint") {
            u32 shape = 0, flags = 0;
            words >> shape >> flags;
            bar();
            LyN::Math::TrMatrix block;
            for (f32& v : block.m) v = floatOf(hex());
            for (f32& v : block.r) v = floatOf(hex());
            block.t = {floatOf(hex()), floatOf(hex()), floatOf(hex())};
            block.flags = hex();
            bar();
            f32 data[9];
            for (f32& v : data) v = floatOf(hex());
            bar();
            const Gear::Vec3 draw{floatOf(hex()), floatOf(hex()), floatOf(hex())};
            bar();
            const f32 expected[3] = {floatOf(hex()), floatOf(hex()), floatOf(hex())};
            LyN::Zones::Zone zone;
            zone.shape = u8(shape);
            zone.flags = u8(flags);
            zone.center = {data[0], data[1], data[2]};
            if (shape == 0) {
                zone.radius = data[3];
            } else {
                zone.min = {data[3], data[4], data[5]};
                zone.max = {data[6], data[7], data[8]};
            }

            const Gear::Vec3 got = zone.randomPoint(block, draw);
            const f32 gotv[3] = {got.x, got.y, got.z};
            for (int i = 0; i < 3; i++) {
                if (shape == 0)
                    ok &= std::fabs(gotv[i] - expected[i]) <= 1e-4f * std::max(1.0f, std::fabs(expected[i]));
                else
                    ok &= bitsOf(gotv[i]) == bitsOf(expected[i]);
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
            if (failed <= 10) std::printf("kit-check MISMATCH: %s\n", line.substr(0, 160).c_str());
        }
    }

    for (const auto& [kind, n] : counts) std::printf("kit-check %s: %zu\n", kind.c_str(), n);
    std::printf("kit-check: %zu checked, %zu mismatches\n", checked, failed);
    return failed ? 1 : 0;
}

}  // namespace Host::Tools
