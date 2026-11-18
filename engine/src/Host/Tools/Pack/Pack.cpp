// zd_pack: the data optimiser's command line (docs/after-finishing/data-optimiser.md). It reads a retail Data folder,
// which it never changes, and writes or checks a data pack in a folder of its own, through the Host::DataPack library.
//
//   zd_pack stats  --data DIR                       the numbers of the source (duplication, textures, classes)
//   zd_pack plan   --data DIR --out DIR [options]   the disk space a pack would need, before writing anything
//   zd_pack pack   --data DIR --out DIR [options]   write the pack
//   zd_pack info   --pack DIR                       a pack's stored bytes by kind, tier and texture class
//   zd_pack verify --pack DIR [--data DIR]          rebuild every content and check it (and against the source)
//   zd_pack astc-sample --data DIR [--every N | --cutouts]   the mobile target's ASTC quality and size on a sample
//   zd_pack cutouts --data DIR                      the cut-out (alpha-tested) textures, to check the mobile target
//
// Options: --target desktop|mobile, --held-back N (0 to 2, default 1: the top level only), --omit-held-back,
// --zstd-level N, --no-flac, --lossy-sound Q (Vorbis quality 0 to 1: the optional evaluation flag, never the default),
// --astc-quality N, --threads N, --replace.
// Ours.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "DataPack/Packer.h"
#include "DataPack/PackReader.h"
#include "DataPack/SourceScan.h"
#include "DataPack/Statistics.h"
#include "DataPack/TexturePolicy.h"
#include "DataPack/Verifier.h"
#include "Tools/Pack/AstcSample.h"

namespace Host::Tools {

namespace {

constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;

struct Arguments {
    std::string command;
    std::filesystem::path data;
    std::filesystem::path out;
    std::filesystem::path pack;
    DataPack::PackOptions options;
    unsigned every = 25;
    bool cutoutsOnly = false;
};

void usage() {
    std::fprintf(
        stderr, "usage: zd_pack stats|plan|pack|info|verify|astc-sample|cutouts [--data DIR] [--out DIR] [--pack DIR]\n"
                "       [--target desktop|mobile] [--held-back 0..2] [--omit-held-back] [--zstd-level N]\n"
                "       [--no-flac] [--lossy-sound 0..1] [--astc-quality 0..100] [--threads N] [--replace]\n"
                "       [--every N] [--cutouts]\n");
}

bool parse(int argc, char** argv, Arguments& arguments) {
    if (argc < 2) return false;
    arguments.command = argv[1];
    for (int i = 2; i < argc; i++) {
        const std::string option = argv[i];
        auto value = [&]() -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs a value\n", option.c_str());
                std::exit(2);
            }

            return argv[++i];
        };

        if (option == "--data") {
            arguments.data = value();
        } else if (option == "--out") {
            arguments.out = value();
        } else if (option == "--pack") {
            arguments.pack = value();
        } else if (option == "--target") {
            const std::string target = value();
            if (target != "desktop" && target != "mobile") return false;
            arguments.options.target = target == "mobile" ? DataPack::Target::Mobile : DataPack::Target::Desktop;
        } else if (option == "--held-back") {
            const int levels = std::atoi(value());
            if (levels < 0 || levels > 2) return false;
            arguments.options.heldBackLevels = u8(levels);
        } else if (option == "--omit-held-back") {
            arguments.options.omitHeldBack = true;
        } else if (option == "--zstd-level") {
            arguments.options.zstdLevel = std::atoi(value());
        } else if (option == "--no-flac") {
            arguments.options.flacSound = false;
        } else if (option == "--lossy-sound") {
            arguments.options.lossyVorbisQuality = float(std::atof(value()));
        } else if (option == "--astc-quality") {
            arguments.options.astcQuality = float(std::atof(value()));
        } else if (option == "--threads") {
            arguments.options.threads = unsigned(std::atoi(value()));
        } else if (option == "--replace") {
            arguments.options.replace = true;
        } else if (option == "--cutouts") {
            arguments.cutoutsOnly = true;
        } else if (option == "--every") {
            arguments.every = unsigned(std::max(1, std::atoi(value())));
        } else {
            std::fprintf(stderr, "unknown option %s\n", option.c_str());
            return false;
        }
    }

    arguments.options.output = arguments.out;
    return true;
}

void printProgress(const DataPack::Progress& progress) {
    if (progress.bytesTotal) {
        std::fprintf(stderr, "\r%-8s %llu / %llu  %.2f / %.2f GiB   ", progress.phase.c_str(),
                     (unsigned long long)progress.done, (unsigned long long)progress.total,
                     double(progress.bytesDone) / kGiB, double(progress.bytesTotal) / kGiB);
    } else {
        std::fprintf(stderr, "\r%-8s %llu / %llu   ", progress.phase.c_str(), (unsigned long long)progress.done,
                     (unsigned long long)progress.total);
    }

    if (progress.done == progress.total) std::fprintf(stderr, "\n");
}

double secondsSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

int run(const Arguments& arguments) {
    DataPack::CancelToken cancel;
    const auto start = std::chrono::steady_clock::now();

    if (arguments.command == "info") {
        if (arguments.pack.empty()) return usage(), 2;
        const DataPack::PackIndex index = DataPack::PackIndex::load(arguments.pack / DataPack::kIndexFileName);
        std::printf("%s", DataPack::packSummary(index).c_str());
        return 0;
    }

    if (arguments.command == "verify") {
        if (arguments.pack.empty()) return usage(), 2;
        DataPack::VerifyOptions options;
        options.threads = arguments.options.threads;
        if (!arguments.data.empty()) options.dataDir = arguments.data;

        const DataPack::VerifyResult result = DataPack::verifyPack(arguments.pack, options, printProgress, cancel);
        std::printf("contents %llu: exact %llu, derived %llu, absent %llu; %.2f GiB rebuilt\n",
                    (unsigned long long)result.contents, (unsigned long long)result.exact,
                    (unsigned long long)result.derived, (unsigned long long)result.absent,
                    double(result.bytesRebuilt) / kGiB);
        if (options.dataDir) {
            std::printf("source entries %llu (%.2f GiB) compared\n", (unsigned long long)result.sourceEntries,
                        double(result.sourceBytes) / kGiB);
        }

        for (const std::string& failure : result.failures) std::printf("FAIL %s\n", failure.c_str());
        std::printf("verify %s in %.0f s\n", result.ok() ? "OK" : "FAILED", secondsSince(start));
        return result.ok() ? 0 : 1;
    }

    if (arguments.data.empty()) return usage(), 2;
    DataPack::ScanOptions scanOptions;
    scanOptions.threads = arguments.options.threads;

    const DataPack::SourceScan scan = DataPack::scanSource(arguments.data, scanOptions, printProgress, cancel);
    const auto decisions = DataPack::classifyTextures(scan, arguments.options.heldBackLevels);
    std::printf("scanned %zu archives, %zu contents in %.0f s\n", scan.archives.size(), scan.contents.size(),
                secondsSince(start));

    if (arguments.command == "astc-sample")
        return astcSample(scan, decisions, arguments.every, arguments.cutoutsOnly, arguments.options);

    if (arguments.command == "cutouts") {
        std::printf("%s", DataPack::cutoutReport(scan, decisions).c_str());
        return 0;
    }

    if (arguments.command == "stats") {
        std::printf("%s", DataPack::scanStatistics(scan, decisions).c_str());
        return 0;
    }

    if (arguments.out.empty()) return usage(), 2;
    const DataPack::PackPlan plan = DataPack::planPack(scan, decisions, arguments.options);
    std::printf("plan: %llu contents, %.2f GiB in; needs at most %.2f GiB, about %.2f GiB; %.2f GiB free\n",
                (unsigned long long)plan.contents, double(plan.inputBytes) / kGiB, double(plan.bytesUpperBound) / kGiB,
                double(plan.bytesEstimate) / kGiB, double(plan.freeBytes) / kGiB);
    if (arguments.command == "plan") return 0;

    if (arguments.command != "pack") return usage(), 2;
    if (!plan.fits()) {
        std::fprintf(stderr, "not enough free space for the estimate\n");
        return 1;
    }

    const DataPack::PackResult result = DataPack::pack(scan, decisions, arguments.options, printProgress, cancel);
    std::printf(
        "packed %llu contents in %llu chunks: %.2f GiB of segments, %.1f MiB index, %.2f GiB left out; %.0f s\n",
        (unsigned long long)result.contents, (unsigned long long)result.chunks, double(result.storedBytes) / kGiB,
        double(result.indexBytes) / (1024.0 * 1024.0), double(result.omittedBytes) / kGiB, secondsSince(start));
    return 0;
}

}  // namespace

}  // namespace Host::Tools

int main(int argc, char** argv) {
    Host::Tools::Arguments arguments;
    if (!Host::Tools::parse(argc, argv, arguments)) {
        Host::Tools::usage();
        return 2;
    }

    try {
        return Host::Tools::run(arguments);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "zd_pack: %s\n", error.what());
        return 1;
    }
}
