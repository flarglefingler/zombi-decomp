#include "BigFile/Archive.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#include "BigFile/ChunkCache.h"
#include "BigFile/Lzo.h"
#include "Gear/Bytes.h"
#include "Gear/Logging/Log.h"

// Archive (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Archive.cpp                        (no class of its own)
//   OpenFiles.cpp                      (no class of its own)

namespace LyN::BigFile {

namespace {

constexpr u32 kUnusedChunkRow = 0xF8F8F8F8;

std::atomic<u64> nextArchiveId{1};

}  // namespace

Archive::Archive(std::filesystem::path path) : id_(nextArchiveId++), path_(std::move(path)) {
    const std::shared_ptr<const OpenFile> file = OpenFiles::shared().get(path_);
    const OpenFile& f = *file;
    std::vector<u8> header = f.read(0, 0x70);

    if (std::memcmp(header.data(), "ABE\0", 4) != 0) throw Gear::LoadError(path_.string() + ": bad magic");

    u64 filesOff = Gear::readU64(&header[0x28]);
    u64 chunksOff = Gear::readU64(&header[0x38]);
    u32 fileCount = Gear::readU32(&header[0x40]);

    std::vector<u8> table = f.read(filesOff + 16, size_t(fileCount) * (24 + 0x60));
    entries_.resize(fileCount);
    for (u32 i = 0; i < fileCount; i++) {
        const u8* row = &table[size_t(i) * 24];
        const u8* name = &table[size_t(fileCount) * 24 + size_t(i) * 0x60];
        Entry& e = entries_[i];

        e.offset = Gear::readU64(row);
        e.size = Gear::readU64(row + 8);
        e.key = Gear::readU32(row + 16);
        e.name.assign(reinterpret_cast<const char*>(name), strnlen(reinterpret_cast<const char*>(name), 0x40));
    }

    // The chunk table is a chain of blocks (0xC1BCE0): header +0x20 blocks from +0x38, each
    // {u32 rows, pad, u64 the next block's offset} and its rows, of which only as many are taken
    // as the archive's chunk count (+0x54) leaves. One block in 513 archives, two in 18 (their
    // second block maps the files the first doesn't: the .nav of four Safe House and Ravens Flat
    // mission worlds among them).
    const u32 blocks = Gear::readU32(&header[0x20]);
    const u32 chunkCount = Gear::readU32(&header[0x54]);
    u64 blockOff = chunksOff;
    u32 taken = 0;

    for (u32 b = 0; b < blocks; b++) {
        std::vector<u8> blockHeader = f.read(blockOff, 16);
        const u32 rows = Gear::readU32(blockHeader.data());
        std::vector<u8> chunkTable = f.read(blockOff + 16, size_t(rows) * 32);
        const u32 use = std::min(rows, chunkCount - std::min(chunkCount, taken));

        for (u32 i = 0; i < use; i++) {
            const u8* row = &chunkTable[size_t(i) * 32];
            Chunk c;
            c.unpackedOffset = Gear::readU64(row);
            c.fileOffset = Gear::readU64(row + 8);
            c.size = Gear::readU32(row + 24);
            c.packedSize = Gear::readU32(row + 28);
            if (c.size == kUnusedChunkRow) continue;
            chunks_.push_back(c);
        }

        taken += use;
        blockOff = Gear::readU64(blockHeader.data() + 8);
    }

    std::sort(chunks_.begin(), chunks_.end(),
              [](const Chunk& a, const Chunk& b) { return a.unpackedOffset < b.unpackedOffset; });
}

Archive::~Archive() { ChunkCache::shared().forget(id_); }

// The chunk's packed bytes, read from the archive's (kept open) file, and their LZO decode. Runs on
// whichever thread the shared cache gives it, and holds nothing of the archive but a copy of what it needs.
std::function<std::shared_ptr<const std::vector<u8>>()> Archive::chunkDecoder(const Chunk& chunk) const {
    return [path = path_, chunk] {
        std::vector<u8> packed = OpenFiles::shared().get(path)->read(chunk.fileOffset, chunk.packedSize);
        auto data = std::make_shared<std::vector<u8>>(chunk.size);
        long n = lzo1xDecompress(packed.data(), packed.size(), data->data(), data->size());

        if (n != long(chunk.size)) {
            throw Gear::LoadError(Gear::format("%s: bad LZO chunk at 0x%llx", path.filename().c_str(),
                                               (unsigned long long)chunk.fileOffset));
        }

        return std::shared_ptr<const std::vector<u8>>(std::move(data));
    };
}

std::shared_ptr<const std::vector<u8>> Archive::chunkData(const Chunk& chunk) const {
    return ChunkCache::shared().get({id_, chunk.unpackedOffset}, chunkDecoder(chunk));
}

std::vector<u8> Archive::read(const Entry& entry) const { return read(entry, 0, entry.size); }

std::vector<u8> Archive::read(const Entry& entry, u64 offset, u64 size) const {
    offset = std::min(offset, entry.size);
    size = std::min(size, entry.size - offset);
    std::vector<u8> out;
    out.reserve(size);
    u64 pos = entry.offset + offset;
    const u64 end = pos + size;
    if (size == 0) return out;

    // The chunks that cover [pos, end)
    std::vector<const Chunk*> covering;
    u64 covered = pos;
    for (const Chunk& c : chunks_) {
        u64 cEnd = c.unpackedOffset + c.size;
        if (cEnd <= covered || c.unpackedOffset >= end) continue;
        if (c.unpackedOffset > covered) break;
        covering.push_back(&c);
        covered = std::min(end, cEnd);
        if (covered == end) break;
    }

    if (covered != end) {
        throw Gear::LoadError(
            Gear::format("%s: %s not mapped by the chunk table", path_.filename().c_str(), entry.name.c_str()));
    }

    // A file over several chunks has them decoded side by side on the cache's workers
    std::vector<std::shared_future<ChunkCache::Data>> pending;
    if (covering.size() > 1) {
        for (const Chunk* c : covering)
            pending.push_back(ChunkCache::shared().request({id_, c->unpackedOffset}, chunkDecoder(*c)));
    }

    for (size_t i = 0; i < covering.size(); i++) {
        const Chunk& c = *covering[i];
        const ChunkCache::Data data = pending.empty() ? chunkData(c) : pending[i].get();
        u64 take = std::min(end, c.unpackedOffset + c.size) - pos;
        const u8* src = data->data() + (pos - c.unpackedOffset);

        out.insert(out.end(), src, src + take);
        pos += take;
    }

    return out;
}

Library::Library(const std::filesystem::path& dataDir) {
    std::vector<std::filesystem::path> paths;
    for (const auto& de : std::filesystem::directory_iterator(dataDir)) {
        if (de.path().extension() == ".bfz") paths.push_back(de.path());
    }

    std::sort(paths.begin(), paths.end());
    for (const auto& p : paths) {
        try {
            archives_.push_back(std::make_unique<Archive>(p));
        } catch (const Gear::LoadError& e) {
            Gear::logCoded("BIGfile", Gear::Severity::Warning, 9001, "skipping archive: %s", e.what());
        }
    }

    for (const auto& a : archives_) {
        for (const Entry& e : a->entries()) {
            // The first archive wins; copies are identical, and the rest are kept as fallbacks.
            if (!index_.emplace(e.key, Location{a.get(), &e}).second)
                otherCopies_.emplace(e.key, Location{a.get(), &e});
        }
    }
}

std::optional<Library::Location> Library::find(u32 key) const {
    auto it = index_.find(key);
    if (it == index_.end()) return std::nullopt;
    return it->second;
}

std::optional<std::vector<u8>> Library::read(u32 key) const {
    auto loc = find(key);
    if (!loc) return std::nullopt;
    try {
        return loc->archive->read(*loc->entry);
    } catch (const Gear::LoadError&) {
        auto [begin, end] = otherCopies_.equal_range(key);
        for (auto it = begin; it != end; ++it) {
            try {
                return it->second.archive->read(*it->second.entry);
            } catch (const Gear::LoadError&) {}
        }

        throw;
    }
}

std::string Library::nameOf(u32 key) const {
    auto loc = find(key);
    return loc ? loc->entry->name : std::string();
}

u32 Library::keyByName(std::string_view name) const {
    auto lower = [](std::string_view in) {
        std::string out(in);
        for (char& c : out) c = char(std::tolower(u8(c)));
        return out;
    };

    std::call_once(namesOnce_, [&] {
        for (const auto& archive : archives_)
            for (const Entry& e : archive->entries()) keysByName_.try_emplace(lower(e.name), e.key);
    });

    auto it = keysByName_.find(lower(name));
    return it == keysByName_.end() ? 0 : it->second;
}

OpenFile::OpenFile(const std::filesystem::path& path) : fd_(::open(path.c_str(), O_RDONLY)) {
    if (fd_ < 0) throw Gear::LoadError("can't open " + path.string());
}

OpenFile::~OpenFile() {
    if (fd_ >= 0) ::close(fd_);
}

std::vector<u8> OpenFile::read(u64 offset, size_t size) const {
    std::vector<u8> buf(size);
    size_t done = 0;
    while (done < size) {
        ssize_t n = ::pread(fd_, buf.data() + done, size - done, off_t(offset + done));
        if (n <= 0) throw Gear::LoadError("short read");
        done += size_t(n);
    }

    return buf;
}

OpenFiles& OpenFiles::shared() {
    static OpenFiles* files = new OpenFiles;  // (never destroyed: a thread may still read at exit)
    return *files;
}

std::shared_ptr<const OpenFile> OpenFiles::get(const std::filesystem::path& path) {
    const std::string key = path.string();
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = byPath_.find(key); it != byPath_.end()) {
        recent_.splice(recent_.begin(), recent_, it->second);
        return it->second->second;
    }

    auto file = std::make_shared<const OpenFile>(path);
    recent_.emplace_front(key, file);
    byPath_[key] = recent_.begin();
    while (recent_.size() > kCapacity) {
        byPath_.erase(recent_.back().first);
        recent_.pop_back();
    }

    return file;
}

}  // namespace LyN::BigFile
