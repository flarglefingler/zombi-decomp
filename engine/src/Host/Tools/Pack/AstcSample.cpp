#include "Tools/Pack/AstcSample.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <tuple>

#include "DataPack/AstcEncode.h"
#include "DataPack/BlockDecode.h"
#include "DataPack/ParallelFor.h"
#include "DataPack/Statistics.h"

namespace Host::Tools {

namespace {

constexpr double kMiB = 1024.0 * 1024.0;
constexpr double kPi = 3.14159265358979323846;
constexpr u8 kAlphaTestThreshold = 128;  // the alpha test at 0.5 (BasicRabbids +0x60's default)

struct Row {
    u64 count = 0;
    u64 bcBytes = 0;
    u64 astcBytes = 0;
    double psnrSum = 0;
    double psnrMin = 1e9;
    double alphaPsnrSum = 0;
    u64 alphaCount = 0;
    double angleSum = 0;  // normal maps: mean angle in degrees
    u64 cutoutTexels = 0;
    u64 cutoutFlips = 0;
    u64 pixels = 0;
    double seconds = 0;
};

double psnr(double meanSquaredError) {
    return meanSquaredError <= 0 ? 99.0 : 10.0 * std::log10(255.0 * 255.0 / meanSquaredError);
}

// The normal a two-channel texel holds (x, y in 0..255, z rebuilt), as the shaders' BC5 path does
void normalOf(u8 x, u8 y, double out[3]) {
    out[0] = x / 127.5 - 1.0;
    out[1] = y / 127.5 - 1.0;
    out[2] = std::sqrt(std::max(0.0, 1.0 - out[0] * out[0] - out[1] * out[1]));
}

}  // namespace

int astcSample(const DataPack::SourceScan& scan, const std::vector<DataPack::TextureDecision>& decisions,
               unsigned every, bool cutoutsOnly, const DataPack::PackOptions& options) {
    if (!DataPack::astcAvailable()) {
        std::fprintf(stderr, "zd_pack: built without astcenc (ZD_ASTCENC_ROOT)\n");
        return 1;
    }

    std::vector<u32> sample;
    u64 seen = 0;
    const auto cutouts = cutoutsOnly ? DataPack::cutoutTextures(scan) : std::map<u32, std::set<std::string>>();
    for (u32 index = 0; index < scan.contents.size(); index++) {
        const DataPack::SourceContent& content = scan.contents[index];
        if (content.kind != DataPack::ContentKind::Texture || content.texture->faces != 1) continue;
        if (!DataPack::isBlockCompressedFormat(content.texture->format)) continue;
        if (cutoutsOnly) {
            if (cutouts.count(index)) sample.push_back(index);
            continue;
        }

        if (seen++ % every == 0) sample.push_back(index);
    }

    using Key = std::tuple<int, int, int>;  // class, role, format
    std::map<Key, Row> rows;
    std::mutex mutex;
    const unsigned threads = DataPack::resolveThreads(options.threads);
    std::vector<std::unique_ptr<DataPack::AstcEncoder>> encoders;
    std::vector<DataPack::AstcEncoder*> free;
    for (unsigned i = 0; i < threads; i++) {
        encoders.push_back(std::make_unique<DataPack::AstcEncoder>(options.astcQuality));
        free.push_back(encoders.back().get());
    }

    DataPack::parallelFor(sample.size(), threads, 1, [&](size_t i) {
        DataPack::AstcEncoder* encoder;
        {
            std::lock_guard<std::mutex> lock(mutex);
            encoder = free.back();
            free.pop_back();
        }

        const u32 index = sample[i];
        const DataPack::TextureLayout& layout = *scan.contents[index].texture;
        const DataPack::TextureDecision& decision = decisions[index];
        const std::vector<u8> bytes = scan.readContent(index);
        bool normalLayout = false;
        const u32 block = DataPack::astcBlockFor(decision, layout.format, &normalLayout);

        Row local;
        local.count = 1;
        const auto start = std::chrono::steady_clock::now();
        for (const DataPack::TextureLevelPiece& level : layout.levels) {
            local.bcBytes += level.pixelSize;
            const std::vector<u8> source =
                DataPack::decodeTextureLevel(layout.format, level.width, level.height,
                                             std::span<const u8>(bytes).subspan(level.pixelOffset, level.pixelSize));
            const std::vector<u8> astc = encoder->encode(source, level.width, level.height, block, normalLayout);
            local.astcBytes += astc.size();
            if (level.level != 0) continue;

            // Quality of the top level
            const std::vector<u8> decoded = encoder->decode(astc, level.width, level.height, block, normalLayout);
            const size_t texels = size_t(level.width) * level.height;
            double colourError = 0, alphaError = 0, angle = 0;
            bool hasAlpha = false, hasCutout = false;
            for (size_t t = 0; t < texels; t++) {
                const u8* a = &source[t * 4];
                const u8* b = &decoded[t * 4];
                if (normalLayout) {
                    double first[3], second[3];
                    normalOf(a[0], a[1], first);
                    normalOf(b[0], b[3], second);
                    const double dot =
                        std::clamp(first[0] * second[0] + first[1] * second[1] + first[2] * second[2], -1.0, 1.0);
                    angle += std::acos(dot) * 180.0 / kPi;
                    const double dx = double(a[0]) - b[0], dy = double(a[1]) - b[3];
                    colourError += (dx * dx + dy * dy) / 2.0;
                    continue;
                }

                for (int c = 0; c < 3; c++) colourError += (double(a[c]) - b[c]) * (double(a[c]) - b[c]) / 3.0;
                if (a[3] != 255) hasAlpha = true;
                if (a[3] == 0) hasCutout = true;
                alphaError += (double(a[3]) - b[3]) * (double(a[3]) - b[3]);
            }

            const double rgbPsnr = psnr(colourError / double(texels));
            local.psnrSum = rgbPsnr;
            local.psnrMin = rgbPsnr;
            local.pixels = texels;
            if (normalLayout) local.angleSum = angle / double(texels);
            if (hasAlpha) {
                local.alphaPsnrSum = psnr(alphaError / double(texels));
                local.alphaCount = 1;
            }

            if (cutoutsOnly ? hasAlpha : (hasCutout && layout.format == DataPack::kFormatDxt1)) {
                for (size_t t = 0; t < texels; t++) {
                    local.cutoutTexels++;
                    if ((source[t * 4 + 3] >= kAlphaTestThreshold) != (decoded[t * 4 + 3] >= kAlphaTestThreshold)) {
                        local.cutoutFlips++;
                    }
                }
            }
        }

        local.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

        std::lock_guard<std::mutex> lock(mutex);
        Row& row = rows[{int(decision.textureClass), int(decision.role), int(layout.format)}];
        row.count += local.count;
        row.bcBytes += local.bcBytes;
        row.astcBytes += local.astcBytes;
        row.psnrSum += local.psnrSum;
        row.psnrMin = std::min(row.psnrMin, local.psnrMin);
        row.alphaPsnrSum += local.alphaPsnrSum;
        row.alphaCount += local.alphaCount;
        row.angleSum += local.angleSum;
        row.cutoutTexels += local.cutoutTexels;
        row.cutoutFlips += local.cutoutFlips;
        row.pixels += local.pixels;
        row.seconds += local.seconds;
        free.push_back(encoder);
    });

    static const char* kRoles[] = {"colour", "normal", "encoded"};
    static const char* kFormats[] = {"A8R8G8B8", "", "", "", "", "", "", "", "", "DXT1", "DXT3", "DXT5"};
    std::printf("ASTC sample: %s, %zu textures, astcenc effort %.0f\n",
                cutoutsOnly ? "every cut-out BC texture" : ("every " + std::to_string(every) + "th BC texture").c_str(),
                sample.size(), options.astcQuality);
    std::printf("%-14s %-8s %-5s %5s %6s %8s %8s %6s %7s %7s %7s %7s %8s\n", "class", "role", "fmt", "n", "block",
                "BC MiB", "ASTC MiB", "ratio", "PSNR", "minPSNR", "aPSNR", "angle", "cutflip");
    Row total;
    for (const auto& [key, row] : rows) {
        const auto [textureClass, role, format] = key;
        DataPack::TextureDecision decision;
        decision.textureClass = DataPack::TextureClass(textureClass);
        decision.role = DataPack::TextureRole(role);
        bool normalLayout = false;
        const u32 block = DataPack::astcBlockFor(decision, u8(format), &normalLayout);
        const char* formatName = format == DataPack::kFormatBc4   ? "BC4"
                                 : format == DataPack::kFormatBc5 ? "BC5"
                                                                  : kFormats[format];
        char angle[16] = "-", alpha[16] = "-", cutout[16] = "-";
        if (normalLayout) std::snprintf(angle, sizeof angle, "%.2f", row.angleSum / double(row.count));
        if (row.alphaCount) std::snprintf(alpha, sizeof alpha, "%.1f", row.alphaPsnrSum / double(row.alphaCount));
        if (row.cutoutTexels)
            std::snprintf(cutout, sizeof cutout, "%.3f%%", 100.0 * double(row.cutoutFlips) / double(row.cutoutTexels));
        std::printf("%-14s %-8s %-5s %5llu %3ux%-2u %8.1f %8.1f %6.2f %7.1f %7.1f %7s %7s %8s\n",
                    DataPack::textureClassName(decision.textureClass), kRoles[role], formatName,
                    (unsigned long long)row.count, block, block, double(row.bcBytes) / kMiB,
                    double(row.astcBytes) / kMiB, double(row.astcBytes) / double(row.bcBytes ? row.bcBytes : 1),
                    row.psnrSum / double(row.count), row.psnrMin, alpha, angle, cutout);
        total.count += row.count;
        total.bcBytes += row.bcBytes;
        total.astcBytes += row.astcBytes;
        total.pixels += row.pixels;
        total.seconds += row.seconds;
    }

    std::printf("total: %llu textures, BC %.1f MiB -> ASTC %.1f MiB (%.2f); encode %.2f s per Mpixel of top level "
                "(all levels, one thread)\n",
                (unsigned long long)total.count, double(total.bcBytes) / kMiB, double(total.astcBytes) / kMiB,
                double(total.astcBytes) / double(total.bcBytes ? total.bcBytes : 1),
                total.seconds / (double(total.pixels ? total.pixels : 1) / 1e6));
    return 0;
}

}  // namespace Host::Tools
