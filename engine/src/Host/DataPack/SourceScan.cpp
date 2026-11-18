#include "DataPack/SourceScan.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <map>
#include <mutex>

#include "DataPack/ParallelFor.h"
#include "K3D/Material.h"

namespace Host::DataPack {

namespace {

constexpr size_t kScanBatch = 32;  // consecutive entries a worker takes at a time
constexpr auto kProgressInterval = std::chrono::milliseconds(100);

std::string lowerExtension(const std::string& name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos) return {};
    std::string extension = name.substr(dot + 1);
    for (char& c : extension) c = char(std::tolower(u8(c)));
    return extension;
}

bool isResource(std::span<const u8> bytes) {
    if (bytes.size() < kResourceHeaderBytes) return false;
    const u32 section1 = Gear::readU32(bytes.data());
    const u32 section2 = Gear::readU32(bytes.data() + 8);
    return section1 == Gear::readU32(bytes.data() + 4) && section2 % 12 == 0 &&
           kResourceHeaderBytes + u64(section1) + section2 == bytes.size();
}

// A throttled progress reporter shared by the workers
class Reporter {
public:
    Reporter(const ProgressSink& sink, std::string phase, u64 total, u64 bytesTotal)
        : sink_(sink), phase_(std::move(phase)), total_(total), bytesTotal_(bytesTotal) {}

    void add(u64 items, u64 bytes, const std::string& current) {
        std::lock_guard<std::mutex> lock(mutex_);
        done_ += items;
        bytesDone_ += bytes;
        const auto now = std::chrono::steady_clock::now();
        if (!sink_ || (now - last_ < kProgressInterval && done_ < total_)) return;
        last_ = now;
        sink_({phase_, done_, total_, bytesDone_, bytesTotal_, current});
    }

private:
    const ProgressSink& sink_;
    std::string phase_;
    u64 total_, bytesTotal_;
    u64 done_ = 0, bytesDone_ = 0;
    std::chrono::steady_clock::time_point last_{};
    std::mutex mutex_;
};

void analyse(SourceContent& content, std::vector<u8> bytes) {
    const std::string extension = lowerExtension(content.name);
    if (extension == "tdt") {
        content.texture = parseTextureLayout(bytes);
        if (content.texture) content.kind = ContentKind::Texture;
        return;
    }

    if (extension == "son") {
        content.wave = parseWaveLayout(bytes);
        if (content.wave) content.kind = ContentKind::Sound;
        return;
    }

    if (extension == "bik") {
        content.kind = ContentKind::Video;
        return;
    }

    if (extension == "geo") content.kind = ContentKind::Geometry;
    if (!isResource(bytes)) return;

    LyN::Resource::Resource resource(std::move(bytes));
    content.refs = resource.refs();
    if (extension != "mta") return;

    // A material's layers (LyN::K3D's own reader of zd_MTA_Load, 0x54CAF0); one it can't read keeps no layers
    try {
        const LyN::K3D::Material material = LyN::K3D::parseMaterial(resource);
        for (const LyN::K3D::MaterialLayer& layer : material.layers) {
            // The alpha-test flag of the two classes that have one (0x4FFDC0 and 0x503250 build USE_ALPHATEST from it)
            const bool alphaTest =
                (layer.className == "BasicRabbids" && (layer.classFlags & LyN::K3D::BasicRabbidsFlags::kAlphaTest)) ||
                (layer.className == "SplashRabbids" && (layer.classFlags & LyN::K3D::SplashFlags::kAlphaTest));
            content.materialLayers.push_back({layer.className, layer.textureSlots, alphaTest});
        }
    } catch (const Gear::LoadError&) {}
}

}  // namespace

std::vector<u8> SourceScan::readContent(u32 content) const {
    const SourceContent& row = contents.at(content);
    const LyN::BigFile::Archive& archive = *archives.at(row.archive).archive;
    return archive.read(archive.entries().at(row.entry));
}

std::string SourceScan::extensionOf(u32 key) const {
    auto found = keyNames.find(key);
    return found == keyNames.end() ? std::string() : lowerExtension(found->second);
}

SourceScan scanSource(const std::filesystem::path& dataDir, const ScanOptions& options, const ProgressSink& progress,
                      const CancelToken& cancel) {
    SourceScan scan;
    scan.dataDir = dataDir;

    std::vector<std::filesystem::path> paths;
    for (const auto& item : std::filesystem::directory_iterator(dataDir)) {
        if (item.path().extension() == ".bfz") paths.push_back(item.path());
    }

    std::sort(paths.begin(), paths.end());
    if (paths.empty()) throw Gear::LoadError(dataDir.string() + ": no .bfz archives");

    Sha256 sourceHasher;
    for (const auto& path : paths) {
        SourceArchive archive;
        archive.name = path.filename().string();
        archive.fileSize = std::filesystem::file_size(path);
        archive.archive = std::make_unique<LyN::BigFile::Archive>(path);
        archive.entryContents.assign(archive.archive->entries().size(), 0);
        scan.sourceBytes += archive.fileSize;

        const std::string line = archive.name + '\0' + std::to_string(archive.fileSize) + '\n';
        sourceHasher.update({reinterpret_cast<const u8*>(line.data()), line.size()});
        scan.archives.push_back(std::move(archive));
    }

    scan.sourceDigest = sourceHasher.finish();

    // Pass 1: every entry read and hashed, archive by archive, entries in archive order
    struct Task {
        u32 archive;
        u32 entry;
    };

    std::vector<Task> tasks;
    u64 totalBytes = 0;
    for (u32 a = 0; a < scan.archives.size(); a++) {
        const auto& entries = scan.archives[a].archive->entries();
        std::vector<u32> order(entries.size());
        for (u32 e = 0; e < entries.size(); e++) order[e] = e;
        std::sort(order.begin(), order.end(), [&](u32 x, u32 y) { return entries[x].offset < entries[y].offset; });
        for (u32 e : order) {
            tasks.push_back({a, e});
            totalBytes += entries[e].size;
        }
    }

    std::vector<Digest> digests(tasks.size());
    Reporter hashing(progress, "scan", tasks.size(), totalBytes);
    parallelFor(tasks.size(), options.threads, kScanBatch, [&](size_t index) {
        if (cancel.cancelled()) throw Cancelled();
        const Task& task = tasks[index];
        const LyN::BigFile::Archive& archive = *scan.archives[task.archive].archive;
        const LyN::BigFile::Entry& entry = archive.entries()[task.entry];
        const std::vector<u8> bytes = archive.read(entry);
        digests[index] = sha256(bytes);
        hashing.add(1, bytes.size(), entry.name);
    });

    // Contents numbered in the order they first occur (deterministic whatever the threads did)
    std::map<Digest, u32> contentOf;
    std::unordered_map<u32, Digest> keyDigest;
    for (size_t index = 0; index < tasks.size(); index++) {
        const Task& task = tasks[index];
        const LyN::BigFile::Entry& entry = scan.archives[task.archive].archive->entries()[task.entry];
        auto [found, isNew] = contentOf.emplace(digests[index], u32(scan.contents.size()));
        if (isNew) {
            SourceContent content;
            content.digest = digests[index];
            content.size = entry.size;
            content.archive = task.archive;
            content.entry = task.entry;
            content.name = entry.name;
            scan.contents.push_back(std::move(content));
        }

        const u32 content = found->second;
        scan.contents[content].copies++;
        scan.archives[task.archive].entryContents[task.entry] = content;
        scan.keyNames.try_emplace(entry.key, entry.name);

        auto [first, isFirst] = keyDigest.emplace(entry.key, digests[index]);
        if (isFirst) scan.keyContent.emplace(entry.key, content);
    }

    // Keys whose copies differ (counted once per key)
    std::unordered_map<u32, bool> differing;
    for (size_t index = 0; index < tasks.size(); index++) {
        const Task& task = tasks[index];
        const u32 key = scan.archives[task.archive].archive->entries()[task.entry].key;
        if (keyDigest[key] != digests[index]) differing[key] = true;
    }

    scan.keysWithDifferingCopies = differing.size();

    // Pass 2: each content looked at once
    Reporter looking(progress, "classify", scan.contents.size(), 0);
    parallelFor(scan.contents.size(), options.threads, kScanBatch, [&](size_t index) {
        if (cancel.cancelled()) throw Cancelled();
        SourceContent& content = scan.contents[index];
        analyse(content, scan.readContent(u32(index)));
        looking.add(1, 0, content.name);
    });

    return scan;
}

}  // namespace Host::DataPack
