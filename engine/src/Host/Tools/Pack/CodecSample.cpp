#include "Tools/Pack/CodecSample.h"

#include <chrono>
#include <cstdio>
#include <functional>

#include "BigFile/Lzo.h"
#include "DataPack/BfzFormat.h"
#include "DataPack/BfzSoundChunk.h"
#include "DataPack/LzmaChunk.h"
#include "DataPack/LzoEncode.h"

namespace Host::Tools {

namespace {

using namespace Host::DataPack;
using Clock = std::chrono::steady_clock;

constexpr u64 kSampleBytes = u64(64) << 20;
constexpr double kMiB = 1024.0 * 1024.0;
constexpr const char* kKindNames[] = {"other", "texture", "sound", "geometry", "video"};
constexpr size_t kKinds = 5;

struct Sample {
    std::vector<u8> bytes;
    std::vector<PcmRange> waves;  // offsets in `bytes`
};

double seconds(Clock::time_point since) { return std::chrono::duration<double>(Clock::now() - since).count(); }

using Encode = std::function<std::vector<u8>(std::span<const u8>, u64)>;
using Decode = std::function<std::vector<u8>(std::span<const u8>, size_t)>;

void measure(const char* kind, const char* codec, const Sample& sample, const Encode& encode, const Decode& decode) {
    std::vector<std::vector<u8>> packed;
    u64 packedBytes = 0;
    const auto encodeStart = Clock::now();
    for (u64 at = 0; at < sample.bytes.size(); at += kBfzChunkBytes) {
        const size_t size = size_t(std::min<u64>(kBfzChunkBytes, sample.bytes.size() - at));
        packed.push_back(encode(std::span<const u8>(sample.bytes).subspan(at, size), at));
        packedBytes += packed.back().size();
    }

    const double encodeSeconds = seconds(encodeStart);
    bool good = true;
    const auto decodeStart = Clock::now();
    for (size_t chunk = 0; chunk < packed.size(); chunk++) {
        const u64 at = u64(chunk) * kBfzChunkBytes;
        const size_t size = size_t(std::min<u64>(kBfzChunkBytes, sample.bytes.size() - at));
        const std::vector<u8> back = decode(packed[chunk], size);
        good = good && std::equal(back.begin(), back.end(), sample.bytes.begin() + long(at));
    }

    const double decodeSeconds = seconds(decodeStart);
    const double mib = double(sample.bytes.size()) / kMiB;
    std::printf("%-9s %-11s %8.1f MiB  ratio %.3f  encode %7.1f MiB/s  decode %7.1f MiB/s%s\n", kind, codec, mib,
                double(packedBytes) / double(sample.bytes.size()), mib / encodeSeconds, mib / decodeSeconds,
                good ? "" : "  ROUND TRIP FAILED");
}

}  // namespace

int codecSample(const SourceScan& scan) {
    // Every Nth content of each kind, N chosen so the sample comes near 64 MiB (as planPack samples)
    u64 kindBytes[kKinds] = {}, kindCount[kKinds] = {};
    for (const SourceContent& content : scan.contents) {
        kindBytes[size_t(content.kind)] += content.size;
        kindCount[size_t(content.kind)]++;
    }

    Sample samples[kKinds];
    for (size_t kind = 0; kind < kKinds; kind++) {
        if (kindCount[kind] == 0) continue;
        const u64 average = std::max<u64>(1, kindBytes[kind] / kindCount[kind]);
        const u64 wanted = std::max<u64>(1, std::min(kindCount[kind], kSampleBytes / average));
        const u64 step = std::max<u64>(1, kindCount[kind] / wanted);
        u64 seen = 0;
        Sample& sample = samples[kind];
        for (u32 index = 0; index < scan.contents.size() && sample.bytes.size() < kSampleBytes; index++) {
            const SourceContent& content = scan.contents[index];
            if (size_t(content.kind) != kind || seen++ % step != 0) continue;
            const std::vector<u8> bytes = scan.readContent(index);
            if (content.wave) {
                sample.waves.push_back(
                    {sample.bytes.size() + content.wave->pcmOffset, content.wave->pcmSize, content.wave->format});
            }

            sample.bytes.insert(sample.bytes.end(), bytes.begin(), bytes.end());
        }
    }

    const Encode lzo = [](std::span<const u8> chunk, u64) { return lzo1xCompress(chunk); };
    const Decode lzoDecode = [](std::span<const u8> packed, size_t size) {
        std::vector<u8> out(size);
        if (LyN::BigFile::lzo1xDecompress(packed.data(), packed.size(), out.data(), size) != long(size)) out.clear();
        return out;
    };
    const Encode lzma = [](std::span<const u8> chunk, u64) { return lzmaChunkCompress(chunk); };
    const Decode lzmaDecode = [](std::span<const u8> packed, size_t size) { return lzmaChunkDecompress(packed, size); };

    std::printf(
        "one thread; LZO is the compatible profile's codec, LZMA the exe's type 8, flac-sound ours (type 16)\n");
    for (size_t kind = 0; kind < kKinds; kind++) {
        const Sample& sample = samples[kind];
        if (sample.bytes.empty()) continue;
        measure(kKindNames[kind], "lzo", sample, lzo, lzoDecode);
        measure(kKindNames[kind], "lzma", sample, lzma, lzmaDecode);
        if (!sample.waves.empty()) {
            const Encode flac = [&](std::span<const u8> chunk, u64 at) {
                return soundChunkCompress(chunk, at, sample.waves);
            };
            measure(kKindNames[kind], "flac-sound", sample, flac, soundChunkDecompress);
        }
    }

    return 0;
}

}  // namespace Host::Tools
