#include "DataPack/BfzVerifier.h"

#include <algorithm>
#include <atomic>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include "BigFile/Archive.h"
#include "DataPack/BfzPacker.h"
#include "DataPack/BfzReader.h"
#include "DataPack/Hashing.h"
#include "DataPack/ParallelFor.h"
#include "DataPack/TextureLayout.h"

namespace Host::DataPack {

namespace {

constexpr size_t kJoinsPerTask = 256;
constexpr double kMiB = 1024.0 * 1024.0;

struct Located {
    u32 archive = 0;
    u32 entry = 0;
};

// The folder's archives, open in both readers: ours always, the engine's when every archive is LZO
class Folder {
public:
    Folder(const std::filesystem::path& folder) {
        for (const auto& item : std::filesystem::directory_iterator(folder)) {
            if (item.path().extension() == ".bfz") paths_.push_back(item.path());
        }

        std::sort(paths_.begin(), paths_.end());
        engine_ = true;
        for (const auto& path : paths_) {
            readers_.push_back(std::make_unique<BfzReader>(path));
            if (readers_.back()->type() != BfzType::Lzo) engine_ = false;
        }

        if (engine_) {
            for (const auto& path : paths_) archives_.push_back(std::make_unique<LyN::BigFile::Archive>(path));
        }
    }

    size_t size() const { return paths_.size(); }
    bool engine() const { return engine_; }
    const BfzReader& reader(size_t archive) const { return *readers_[archive]; }
    const std::filesystem::path& path(size_t archive) const { return paths_[archive]; }

    // One entry's bytes: the engine's reader (thread safe), or a BfzReader of the caller's (one per thread)
    std::vector<u8> read(Located at, std::map<u32, std::unique_ptr<BfzReader>>& local) const {
        if (engine_) {
            const LyN::BigFile::Archive& archive = *archives_[at.archive];
            return archive.read(archive.entries().at(at.entry));
        }

        auto& reader = local[at.archive];
        if (!reader) reader = std::make_unique<BfzReader>(paths_[at.archive]);
        return reader->read(reader->entries().at(at.entry));
    }

private:
    std::vector<std::filesystem::path> paths_;
    std::vector<std::unique_ptr<BfzReader>> readers_;
    std::vector<std::unique_ptr<LyN::BigFile::Archive>> archives_;
    bool engine_ = false;
};

// An ASTC .tdt of the retail texture's size, levels and faces
bool derivedTextureMatches(const std::vector<u8>& bytes, const TextureLayout& source) {
    const std::optional<TextureLayout> layout = parseTextureLayout(bytes);
    if (!layout || !isAstcFormat(layout->format)) return false;
    if (layout->mips != source.mips || layout->faces != source.faces) return false;
    for (size_t i = 0; i < layout->levels.size(); i++) {
        if (layout->levels[i].width != source.levels[i].width || layout->levels[i].height != source.levels[i].height) {
            return false;
        }
    }

    return true;
}

}  // namespace

BfzVerifyResult verifyBfzFolder(const std::filesystem::path& folderPath, const SourceScan& scan,
                                const BfzVerifyOptions& options, const ProgressSink& progress,
                                const CancelToken& cancel) {
    BfzVerifyResult result;
    const Folder folder(folderPath);
    result.archives = folder.size();
    result.engineReader = folder.engine();
    const unsigned threads = resolveThreads(options.threads);
    std::mutex mutex;
    auto fail = [&](const std::string& line) {
        std::lock_guard<std::mutex> lock(mutex);
        result.failures.push_back(line);
    };

    // Every key's place; a key in two archives is a failure (the folder stores each once)
    std::unordered_map<u32, Located> places;
    std::unordered_map<std::string, Located> mip0ByName;
    bool hasMip0Archive = false;
    for (u32 a = 0; a < folder.size(); a++) {
        const auto& entries = folder.reader(a).entries();
        const bool mip0Archive = folder.path(a).filename().string().rfind("Mip0_Common_", 0) == 0;
        hasMip0Archive = hasMip0Archive || mip0Archive;
        for (u32 e = 0; e < entries.size(); e++) {
            if (!places.emplace(entries[e].key, Located{a, e}).second) {
                fail(Gear::format("key %08X is in two archives", entries[e].key));
            }

            if (mip0Archive) mip0ByName.emplace(entries[e].name, Located{a, e});
        }
    }

    // Every chunk decoded and its checksum checked
    std::atomic<u64> chunks{0};
    parallelFor(folder.size(), threads, 1, [&](size_t a) {
        if (cancel.cancelled()) throw Cancelled();
        const BfzReader& reader = folder.reader(a);
        for (const BfzReadChunk& chunk : reader.chunks()) {
            try {
                reader.decodeChunk(chunk);
            } catch (const Gear::LoadError& error) {
                fail(error.what());
            }

            chunks++;
        }

        if (progress) progress({"chunks", a + 1, folder.size(), 0, 0, folder.path(a).filename().string()});
    });

    result.chunks = chunks;

    // The retail keys, by archive in table order (a reader's chunk cache then serves its neighbours)
    std::vector<std::vector<std::pair<u32, u32>>> work(folder.size());  // per archive: (entry, key)
    std::unordered_set<u32> retailKeys;
    for (const auto& [key, content] : scan.keyContent) {
        retailKeys.insert(key);
        auto found = places.find(key);
        if (found == places.end()) {
            fail(Gear::format("key %08X (%s) is missing", key,
                              scan.keyNames.count(key) ? scan.keyNames.at(key).c_str() : "?"));
            continue;
        }

        work[found->second.archive].push_back({found->second.entry, key});
    }

    for (auto& list : work) std::sort(list.begin(), list.end());

    std::atomic<u64> exact{0}, derived{0}, bytesRead{0}, archivesDone{0};
    std::vector<u32> pendingJoins;  // keys whose texture lost its top level
    parallelFor(folder.size(), threads, 1, [&](size_t a) {
        if (cancel.cancelled()) throw Cancelled();
        std::map<u32, std::unique_ptr<BfzReader>> local;
        for (const auto& [entry, key] : work[a]) {
            const u32 contentIndex = scan.keyContent.at(key);
            const SourceContent& source = scan.contents[contentIndex];
            std::vector<u8> bytes;
            try {
                bytes = folder.read({u32(a), entry}, local);
            } catch (const Gear::LoadError& error) {
                fail(error.what());
                continue;
            }

            bytesRead += bytes.size();
            if (bytes.size() == source.size && sha256(bytes) == source.digest) {
                exact++;
                continue;
            }

            if (source.kind == ContentKind::Texture && source.texture) {
                const std::optional<TextureLayout> layout = parseTextureLayout(bytes);
                if (layout && layout->faces == 1 && layout->mips + 1 == source.texture->mips) {
                    std::lock_guard<std::mutex> lock(mutex);
                    pendingJoins.push_back(key);
                    continue;
                }

                if (derivedTextureMatches(bytes, *source.texture)) {
                    derived++;
                    continue;
                }
            }

            fail(Gear::format("key %08X (%s) differs from the retail content", key, source.name.c_str()));
        }

        if (progress) progress({"verify", ++archivesDone, folder.size(), 0, 0, folder.path(a).filename().string()});
    });

    // The held-back textures, put back together with their .mip0
    std::sort(pendingJoins.begin(), pendingJoins.end(),
              [&](u32 x, u32 y) { return places.at(x).archive < places.at(y).archive; });
    std::atomic<u64> joined{0}, absent{0};
    std::unordered_set<u32> usedMip0;
    const size_t tasks = (pendingJoins.size() + kJoinsPerTask - 1) / kJoinsPerTask;
    parallelFor(tasks, threads, 1, [&](size_t task) {
        if (cancel.cancelled()) throw Cancelled();
        std::map<u32, std::unique_ptr<BfzReader>> local;
        const size_t end = std::min(pendingJoins.size(), (task + 1) * kJoinsPerTask);
        for (size_t i = task * kJoinsPerTask; i < end; i++) {
            const u32 key = pendingJoins[i];
            const SourceContent& source = scan.contents[scan.keyContent.at(key)];
            const std::string name = scan.keyNames.count(key) ? scan.keyNames.at(key) : std::string();
            auto mip0 = mip0ByName.find(mip0EntryName(name, key, true));
            if (mip0 == mip0ByName.end()) mip0 = mip0ByName.find(mip0EntryName(name, key, false));
            if (mip0 == mip0ByName.end()) {
                if (hasMip0Archive) {
                    fail(Gear::format("key %08X (%s): no .mip0 for its held-back level", key, name.c_str()));
                } else {
                    absent++;
                }

                continue;
            }

            try {
                const std::vector<u8> reduced = folder.read(places.at(key), local);
                const std::vector<u8> top = folder.read(mip0->second, local);
                const std::vector<u8> whole = joinTopLevel(reduced, top);
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    usedMip0.insert(folder.reader(mip0->second.archive).entries()[mip0->second.entry].key);
                }

                if (whole.size() == source.size && sha256(whole) == source.digest) {
                    exact++;
                    joined++;
                } else if (derivedTextureMatches(whole, *source.texture)) {
                    derived++;
                    joined++;
                } else {
                    fail(Gear::format("key %08X (%s): joined with its .mip0 it differs", key, name.c_str()));
                }
            } catch (const Gear::LoadError& error) {
                fail(Gear::format("key %08X (%s): %s", key, name.c_str(), error.what()));
            }
        }
    });

    // Every other key: a .mip0 a texture used, outside the retail keys
    for (const auto& [key, at] : places) {
        if (retailKeys.count(key)) continue;
        result.mip0Entries++;
        if (key < kMip0FirstKey) fail(Gear::format("key %08X is neither retail nor in the .mip0 range", key));
        if (!usedMip0.count(key) && hasMip0Archive) {
            // A .mip0 another key of the same texture used counts as used
            const auto& entry = folder.reader(at.archive).entries()[at.entry];
            bool shared = false;
            for (const auto& other : folder.reader(at.archive).entries()) {
                if (other.offset == entry.offset && usedMip0.count(other.key)) shared = true;
            }

            if (!shared) fail(Gear::format(".mip0 %08X (%s) belongs to no texture", key, entry.name.c_str()));
        }
    }

    // The loose files
    for (const auto& item : std::filesystem::directory_iterator(scan.dataDir)) {
        const std::string name = item.path().filename().string();
        if (!item.is_regular_file() || name.empty() || name[0] == '.' || item.path().extension() == ".bfz") continue;
        std::ifstream a(item.path(), std::ios::binary), b(folderPath / name, std::ios::binary);
        const std::vector<char> left((std::istreambuf_iterator<char>(a)), {});
        const std::vector<char> right((std::istreambuf_iterator<char>(b)), {});
        if (!b || left != right) fail(name + ": the loose file is missing or differs");
        result.looseFiles++;
    }

    result.keys = retailKeys.size();
    result.exact = exact;
    result.derived = derived;
    result.joined = joined;
    result.heldBackAbsent = absent;
    result.bytesRead = bytesRead;
    std::sort(result.failures.begin(), result.failures.end());
    return result;
}

std::string bfzSummary(const std::filesystem::path& folderPath) {
    std::vector<std::filesystem::path> paths;
    for (const auto& item : std::filesystem::directory_iterator(folderPath)) {
        if (item.path().extension() == ".bfz") paths.push_back(item.path());
    }

    std::sort(paths.begin(), paths.end());
    std::string out = Gear::format("%-36s %-10s %8s %10s %10s\n", "archive", "type", "files", "MiB", "unpacked");
    std::map<std::string, std::pair<u64, u64>> byType;  // type -> (file bytes, unpacked bytes)
    u64 files = 0, bytes = 0, unpacked = 0;
    for (const auto& path : paths) {
        const BfzReader reader(path, false);
        u64 archiveUnpacked = 0;
        for (const BfzReadChunk& chunk : reader.chunks()) archiveUnpacked += chunk.size;
        out += Gear::format("%-36s %-10s %8zu %10.1f %10.1f\n", path.filename().c_str(), bfzTypeName(reader.type()),
                            reader.entries().size(), double(reader.fileSize()) / kMiB, double(archiveUnpacked) / kMiB);
        auto& total = byType[bfzTypeName(reader.type())];
        total.first += reader.fileSize();
        total.second += archiveUnpacked;
        files += reader.entries().size();
        bytes += reader.fileSize();
        unpacked += archiveUnpacked;
    }

    for (const auto& [type, total] : byType) {
        out += Gear::format("type %-10s %10.1f MiB of %10.1f MiB unpacked\n", type.c_str(), double(total.first) / kMiB,
                            double(total.second) / kMiB);
    }

    out += Gear::format("%zu archives, %llu files: %.2f GiB (%.2f GiB unpacked)\n", paths.size(),
                        (unsigned long long)files, double(bytes) / (kMiB * 1024), double(unpacked) / (kMiB * 1024));
    return out;
}

}  // namespace Host::DataPack
