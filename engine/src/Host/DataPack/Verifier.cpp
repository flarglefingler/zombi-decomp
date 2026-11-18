#include "DataPack/Verifier.h"

#include <algorithm>
#include <chrono>
#include <mutex>

#include "BigFile/Archive.h"
#include "DataPack/ParallelFor.h"
#include "DataPack/PackReader.h"
#include "DataPack/TextureLayout.h"
#include "DataPack/WaveLayout.h"

namespace Host::DataPack {

namespace {

constexpr size_t kVerifyBatch = 16;
constexpr size_t kFailureLimit = 200;  // failure lines kept (the count is in the number of lines past it)
constexpr auto kProgressInterval = std::chrono::milliseconds(100);

class Tally {
public:
    Tally(VerifyResult& result, const ProgressSink& progress, const char* phase, u64 total)
        : result_(result), progress_(progress), phase_(phase), total_(total) {}

    void fail(const std::string& line) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (result_.failures.size() < kFailureLimit) result_.failures.push_back(line);
    }

    template <class F>
    void update(F change, const std::string& current) {
        std::lock_guard<std::mutex> lock(mutex_);
        change(result_);
        done_++;
        const auto now = std::chrono::steady_clock::now();
        if (!progress_ || (now - last_ < kProgressInterval && done_ < total_)) return;
        last_ = now;
        progress_({phase_, done_, total_, 0, 0, current});
    }

private:
    VerifyResult& result_;
    const ProgressSink& progress_;
    const char* phase_;
    u64 total_;
    u64 done_ = 0;
    std::chrono::steady_clock::time_point last_{};
    std::mutex mutex_;
};

}  // namespace

VerifyResult verifyPack(const std::filesystem::path& folder, const VerifyOptions& options, const ProgressSink& progress,
                        const CancelToken& cancel) {
    const PackReader reader(folder);
    const PackIndex& index = reader.index();
    VerifyResult result;
    result.contents = index.contents.size();

    // A name for each content in the failure lines
    std::vector<u32> nameEntry(index.contents.size(), 0);
    for (u32 e = index.entries.size(); e-- > 0;) nameEntry[index.entries[e].content] = e;

    Tally contents(result, progress, "verify", index.contents.size());
    parallelFor(index.contents.size(), options.threads, kVerifyBatch, [&](size_t i) {
        if (cancel.cancelled()) throw Cancelled();
        const u32 content = u32(i);
        const ContentRow& row = index.contents[content];
        const std::string& name = index.entries[nameEntry[content]].name;

        if (!reader.contentPresent(content)) {
            for (u32 c = row.firstChunk; c < row.firstChunk + row.chunkCount; c++) {
                if (index.chunks[c].segment == kAbsentSegment) continue;
                try {
                    reader.readStored(c);
                } catch (const Gear::LoadError& error) {
                    contents.fail(name + ": " + error.what());
                }
            }

            contents.update([](VerifyResult& r) { r.absent++; }, name);
            return;
        }

        std::vector<u8> bytes;
        try {
            bytes = reader.readContent(content);
        } catch (const Gear::LoadError& error) {
            contents.fail(name + ": " + error.what());
            contents.update([](VerifyResult&) {}, name);
            return;
        }

        bool good = true;
        if (row.transform == Transform::None) {
            good = bytes.size() == row.size && sha256(bytes) == row.digest;
            if (!good) contents.fail(name + ": rebuilt bytes differ from the original");
        } else if (row.transform == Transform::AstcFromBc) {
            const auto layout = parseTextureLayout(bytes);
            good = layout && layout->format == row.textureFormat;
            if (!good) contents.fail(name + ": the derived texture doesn't parse");
        } else {
            const auto wave = parseWaveLayout(bytes);
            good = wave && bytes.size() == row.size;
            if (!good) contents.fail(name + ": the derived wave doesn't parse");
        }

        const bool exact = row.transform == Transform::None;
        const u64 size = bytes.size();
        contents.update(
            [&](VerifyResult& r) {
                r.bytesRebuilt += size;
                if (good && exact) r.exact++;
                if (good && !exact) r.derived++;
            },
            name);
    });

    if (!options.dataDir) return result;

    // The pack against the retail folder: the same archives, and each entry's bytes hash to its content's digest
    std::vector<std::filesystem::path> paths;
    for (const auto& item : std::filesystem::directory_iterator(*options.dataDir)) {
        if (item.path().extension() == ".bfz") paths.push_back(item.path());
    }

    std::sort(paths.begin(), paths.end());
    if (paths.size() != index.archives.size()) {
        result.failures.push_back("the source has " + std::to_string(paths.size()) + " archives, the pack " +
                                  std::to_string(index.archives.size()));
        return result;
    }

    struct Task {
        const LyN::BigFile::Archive* archive;
        u32 entry;       // in the archive
        u32 indexEntry;  // in the pack's entry table
    };

    std::vector<std::unique_ptr<LyN::BigFile::Archive>> archives;
    std::vector<Task> tasks;
    for (size_t a = 0; a < paths.size(); a++) {
        const ArchiveRow& row = index.archives[a];
        if (paths[a].filename().string() != row.name) {
            result.failures.push_back("archive " + paths[a].filename().string() + " is not the pack's " + row.name);
            continue;
        }

        archives.push_back(std::make_unique<LyN::BigFile::Archive>(paths[a]));
        const auto& entries = archives.back()->entries();
        if (entries.size() != row.entryCount) {
            result.failures.push_back(row.name + ": entry count differs");
            continue;
        }

        for (u32 e = 0; e < entries.size(); e++) tasks.push_back({archives.back().get(), e, row.firstEntry + e});
    }

    Tally source(result, progress, "source", tasks.size());
    parallelFor(tasks.size(), options.threads, kVerifyBatch * 2, [&](size_t i) {
        if (cancel.cancelled()) throw Cancelled();
        const Task& task = tasks[i];
        const LyN::BigFile::Entry& entry = task.archive->entries()[task.entry];
        const EntryRow& packed = index.entries[task.indexEntry];
        const std::vector<u8> bytes = task.archive->read(entry);

        if (entry.key != packed.key || sha256(bytes) != index.contents[packed.content].digest) {
            source.fail(entry.name + ": the retail entry differs from the pack's");
        }

        const u64 size = bytes.size();
        source.update(
            [&](VerifyResult& r) {
                r.sourceEntries++;
                r.sourceBytes += size;
            },
            entry.name);
    });

    return result;
}

}  // namespace Host::DataPack
