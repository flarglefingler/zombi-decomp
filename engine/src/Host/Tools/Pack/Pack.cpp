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
//   zd_pack pack   --format bfz --data DIR --out DIR [--profile compatible|compact] [--lzma-textures]
//                                                   a Data folder of retail-format .bfz archives (BfzPacker.h)
//   zd_pack info   --bfz DIR                        its archives, types and sizes
//   zd_pack codec-sample --data DIR                 the .bfz chunk codecs per content kind, on one thread
//   zd_pack verify --bfz DIR --data DIR             every retail key read back from it and compared
//
// Options: --target desktop|mobile, --held-back N (0 to 2, default 1: the top level only), --omit-held-back,
// --zstd-level N, --no-flac, --lossy-sound Q (Vorbis quality 0 to 1: the optional evaluation flag, never the default),
// --astc-quality N, --threads N, --replace. The bfz format holds back the top level only, and only for the mobile
// target.
// Ours.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "DataPack/BfzPacker.h"
#include "DataPack/BfzVerifier.h"
#include "DataPack/Packer.h"
#include "DataPack/PackReader.h"
#include "DataPack/SourceScan.h"
#include "DataPack/Statistics.h"
#include "DataPack/TexturePolicy.h"
#include "DataPack/Verifier.h"
#include "Tools/Pack/AstcSample.h"
#include "Tools/Pack/CodecSample.h"

namespace Host::Tools {

namespace {

constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;

struct Arguments {
    std::string command;
    std::filesystem::path data;
    std::filesystem::path out;
    std::filesystem::path pack;
    std::filesystem::path bfz;
    bool bfzFormat = false;
    DataPack::BfzProfile profile = DataPack::BfzProfile::Compatible;
    bool lzmaTextures = false;
    DataPack::PackOptions options;
    unsigned every = 25;
    bool cutoutsOnly = false;
};

void usage() {
    std::fprintf(
        stderr,
        "usage: zd_pack stats|plan|pack|info|verify|astc-sample|codec-sample|cutouts [--data DIR] [--out DIR] [--pack DIR]\n"
        "       [--format pack|bfz] [--profile compatible|compact] [--lzma-textures] [--bfz DIR]\n"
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
        } else if (option == "--bfz") {
            arguments.bfz = value();
        } else if (option == "--format") {
            const std::string format = value();
            if (format != "pack" && format != "bfz") return false;
            arguments.bfzFormat = format == "bfz";
        } else if (option == "--profile") {
            const std::string profile = value();
            if (profile != "compatible" && profile != "compact") return false;
            arguments.profile = profile == "compact" ? DataPack::BfzProfile::Compact : DataPack::BfzProfile::Compatible;
        } else if (option == "--lzma-textures") {
            arguments.lzmaTextures = true;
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

// The bfz format's dedup only keeps the source's unique bytes; its LZO comes out near the retail ratio (0.84) and the
// compact profile below it, so the unique bytes are the bound the space check uses
int packBfz(const Arguments& arguments, const DataPack::SourceScan& scan,
            const std::vector<DataPack::TextureDecision>& decisions, std::chrono::steady_clock::time_point start,
            DataPack::CancelToken& cancel) {
    DataPack::BfzOptions options;
    options.output = arguments.out;
    options.target = arguments.options.target;
    options.profile = arguments.profile;
    options.omitHeldBack = arguments.options.omitHeldBack;
    options.lzmaTextures = arguments.lzmaTextures;
    options.astcQuality = arguments.options.astcQuality;
    options.threads = arguments.options.threads;
    options.replace = arguments.options.replace;

    const DataPack::BfzPlan plan = DataPack::planBfz(scan, decisions, options);
    u64 sourceBytes = 0;
    std::map<DataPack::BfzType, size_t> types;
    for (const DataPack::BfzArchivePlan& archive : plan.archives) {
        sourceBytes += archive.sourceBytes;
        types[archive.type]++;
    }

    std::printf("plan: %zu archives of %llu keys and %llu contents (%.2f GiB unique); %llu textures split, %llu .mip0 "
                "entries (%llu named with their key); %zu loose files\n",
                plan.archives.size(), (unsigned long long)plan.keys, (unsigned long long)plan.contents,
                double(sourceBytes) / kGiB, (unsigned long long)plan.splitTextures,
                (unsigned long long)plan.mip0Entries, (unsigned long long)plan.mip0NamesWithKey,
                plan.looseFiles.size());
    for (const auto& [type, count] : types)
        std::printf("  %zu archives of type %s\n", count, DataPack::bfzTypeName(type));
    if (arguments.command == "plan") return 0;

    std::error_code error;
    std::filesystem::create_directories(arguments.out, error);
    const auto space = std::filesystem::space(arguments.out, error);
    if (!error && space.available < sourceBytes) {
        std::fprintf(stderr, "not enough free space: %.2f GiB free for up to %.2f GiB\n",
                     double(space.available) / kGiB, double(sourceBytes) / kGiB);
        return 1;
    }

    const DataPack::BfzResult result = DataPack::writeBfzFolder(scan, decisions, options, printProgress, cancel);
    std::map<DataPack::BfzType, std::pair<u64, u64>> byType;
    for (const DataPack::BfzArchiveResult& archive : result.archives) {
        byType[archive.type].first += archive.fileBytes;
        byType[archive.type].second += archive.unpackedBytes;
    }

    for (const auto& [type, bytes] : byType) {
        std::printf("  %-10s %.2f GiB from %.2f GiB unpacked\n", DataPack::bfzTypeName(type),
                    double(bytes.first) / kGiB, double(bytes.second) / kGiB);
    }

    std::printf("wrote %zu archives: %.2f GiB, %.1f MiB of loose files, %.2f GiB held back left out; %.0f s\n",
                result.archives.size(), double(result.fileBytes) / kGiB, double(result.looseBytes) / (1024.0 * 1024.0),
                double(result.omittedBytes) / kGiB, secondsSince(start));
    return 0;
}

int verifyBfz(const Arguments& arguments, std::chrono::steady_clock::time_point start, DataPack::CancelToken& cancel) {
    if (arguments.data.empty()) return usage(), 2;
    DataPack::ScanOptions scanOptions;
    scanOptions.threads = arguments.options.threads;
    const DataPack::SourceScan scan = DataPack::scanSource(arguments.data, scanOptions, printProgress, cancel);

    DataPack::BfzVerifyOptions options;
    options.threads = arguments.options.threads;
    const DataPack::BfzVerifyResult result =
        DataPack::verifyBfzFolder(arguments.bfz, scan, options, printProgress, cancel);
    std::printf("%llu archives, %llu chunks checked; read through %s\n", (unsigned long long)result.archives,
                (unsigned long long)result.chunks,
                result.engineReader ? "LyN::BigFile::Archive (the engine's reader)" : "BfzReader");
    std::printf("retail keys %llu: exact %llu, derived %llu (joined with a .mip0: %llu), held back and left out %llu; "
                ".mip0 entries %llu; loose files %llu; %.2f GiB read\n",
                (unsigned long long)result.keys, (unsigned long long)result.exact, (unsigned long long)result.derived,
                (unsigned long long)result.joined, (unsigned long long)result.heldBackAbsent,
                (unsigned long long)result.mip0Entries, (unsigned long long)result.looseFiles,
                double(result.bytesRead) / kGiB);
    for (const std::string& failure : result.failures) std::printf("FAIL %s\n", failure.c_str());
    std::printf("verify %s in %.0f s\n", result.ok() ? "OK" : "FAILED", secondsSince(start));
    return result.ok() ? 0 : 1;
}

int run(const Arguments& arguments) {
    DataPack::CancelToken cancel;
    const auto start = std::chrono::steady_clock::now();

    if (arguments.command == "info" && !arguments.bfz.empty()) {
        std::printf("%s", DataPack::bfzSummary(arguments.bfz).c_str());
        return 0;
    }

    if (arguments.command == "info") {
        if (arguments.pack.empty()) return usage(), 2;
        const DataPack::PackIndex index = DataPack::PackIndex::load(arguments.pack / DataPack::kIndexFileName);
        std::printf("%s", DataPack::packSummary(index).c_str());
        return 0;
    }

    if (arguments.command == "verify" && !arguments.bfz.empty()) return verifyBfz(arguments, start, cancel);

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

    if (arguments.command == "codec-sample") return codecSample(scan);

    if (arguments.command == "cutouts") {
        std::printf("%s", DataPack::cutoutReport(scan, decisions).c_str());
        return 0;
    }

    if (arguments.command == "stats") {
        std::printf("%s", DataPack::scanStatistics(scan, decisions).c_str());
        return 0;
    }

    if (arguments.out.empty()) return usage(), 2;
    if (arguments.bfzFormat) {
        if (arguments.command != "pack" && arguments.command != "plan") return usage(), 2;
        return packBfz(arguments, scan, decisions, start, cancel);
    }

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
