#include "big/archive.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstring>

#include "big/lzo.h"
#include "core/bytes.h"
#include "core/log.h"

namespace big {
namespace {

constexpr u32 kUnusedChunkRow = 0xF8F8F8F8;
constexpr size_t kChunkCacheSize = 6;

// Opens per read: there are 531 archives, more than the default open-file limit.
class File {
public:
    explicit File(const std::filesystem::path& path) : fd_(::open(path.c_str(), O_RDONLY)) {
        if (fd_ < 0) throw core::LoadError("can't open " + path.string());
    }
    ~File() {
        if (fd_ >= 0) ::close(fd_);
    }
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    std::vector<u8> read(u64 offset, size_t size) const {
        std::vector<u8> buf(size);
        size_t done = 0;
        while (done < size) {
            ssize_t n = ::pread(fd_, buf.data() + done, size - done, off_t(offset + done));
            if (n <= 0) throw core::LoadError("short read");
            done += size_t(n);
        }
        return buf;
    }

private:
    int fd_;
};

}  // namespace

Archive::Archive(std::filesystem::path path) : path_(std::move(path)) {
    File f(path_);
    std::vector<u8> header = f.read(0, 0x70);
    if (std::memcmp(header.data(), "ABE\0", 4) != 0) throw core::LoadError(path_.string() + ": bad magic");

    u64 filesOff = core::readU64(&header[0x28]);
    u64 chunksOff = core::readU64(&header[0x38]);
    u32 fileCount = core::readU32(&header[0x40]);

    std::vector<u8> table = f.read(filesOff + 16, size_t(fileCount) * (24 + 0x60));
    entries_.resize(fileCount);
    for (u32 i = 0; i < fileCount; i++) {
        const u8* row = &table[size_t(i) * 24];
        const u8* name = &table[size_t(fileCount) * 24 + size_t(i) * 0x60];
        Entry& e = entries_[i];
        e.offset = core::readU64(row);
        e.size = core::readU64(row + 8);
        e.key = core::readU32(row + 16);
        e.name.assign(reinterpret_cast<const char*>(name), strnlen(reinterpret_cast<const char*>(name), 0x40));
    }

    // The chunk table is a chain of blocks (0xC1BCE0): header +0x20 blocks from +0x38, each
    // {u32 rows, pad, u64 the next block's offset} and its rows, of which only as many are taken
    // as the archive's chunk count (+0x54) leaves. One block in 513 archives, two in 18 (their
    // second block maps the files the first doesn't: the .nav of four Safe House and Ravens Flat
    // mission worlds among them).
    const u32 blocks = core::readU32(&header[0x20]);
    const u32 chunkCount = core::readU32(&header[0x54]);
    u64 blockOff = chunksOff;
    u32 taken = 0;
    for (u32 b = 0; b < blocks; b++) {
        std::vector<u8> blockHeader = f.read(blockOff, 16);
        const u32 rows = core::readU32(blockHeader.data());
        std::vector<u8> chunkTable = f.read(blockOff + 16, size_t(rows) * 32);
        const u32 use = std::min(rows, chunkCount - std::min(chunkCount, taken));
        for (u32 i = 0; i < use; i++) {
            const u8* row = &chunkTable[size_t(i) * 32];
            Chunk c;
            c.unpackedOffset = core::readU64(row);
            c.fileOffset = core::readU64(row + 8);
            c.size = core::readU32(row + 24);
            c.packedSize = core::readU32(row + 28);
            if (c.size == kUnusedChunkRow) continue;
            chunks_.push_back(c);
        }
        taken += use;
        blockOff = core::readU64(blockHeader.data() + 8);
    }
    std::sort(chunks_.begin(), chunks_.end(),
              [](const Chunk& a, const Chunk& b) { return a.unpackedOffset < b.unpackedOffset; });
}

std::shared_ptr<const std::vector<u8>> Archive::chunkData(const Chunk& chunk) const {
    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        for (auto& [offset, data] : cache_) {
            if (offset == chunk.unpackedOffset) return data;
        }
    }
    std::vector<u8> packed = File(path_).read(chunk.fileOffset, chunk.packedSize);
    auto data = std::make_shared<std::vector<u8>>(chunk.size);
    long n = lzo1xDecompress(packed.data(), packed.size(), data->data(), data->size());
    if (n != long(chunk.size)) {
        throw core::LoadError(core::format("%s: bad LZO chunk at 0x%llx", path_.filename().c_str(),
                                           (unsigned long long)chunk.fileOffset));
    }
    std::lock_guard<std::mutex> lock(cacheMutex_);
    cache_.insert(cache_.begin(), {chunk.unpackedOffset, data});
    if (cache_.size() > kChunkCacheSize) cache_.pop_back();
    return data;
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
    for (const Chunk& c : chunks_) {
        u64 cEnd = c.unpackedOffset + c.size;
        if (cEnd <= pos || c.unpackedOffset >= end) continue;
        if (c.unpackedOffset > pos) break;
        auto data = chunkData(c);
        u64 take = std::min(end, cEnd) - pos;
        const u8* src = data->data() + (pos - c.unpackedOffset);
        out.insert(out.end(), src, src + take);
        pos += take;
        if (pos == end) break;
    }
    if (pos != end) {
        throw core::LoadError(core::format("%s: %s not mapped by the chunk table", path_.filename().c_str(),
                                           entry.name.c_str()));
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
        } catch (const core::LoadError& e) {
            LOG_WARN("skipping archive: %s", e.what());
        }
    }
    for (const auto& a : archives_) {
        for (const Entry& e : a->entries()) {
            // The first archive wins; copies are identical, and the rest are kept as fallbacks.
            if (!index_.emplace(e.key, Location{a.get(), &e}).second) otherCopies_.emplace(e.key, Location{a.get(), &e});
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
    } catch (const core::LoadError&) {
        auto [begin, end] = otherCopies_.equal_range(key);
        for (auto it = begin; it != end; ++it) {
            try {
                return it->second.archive->read(*it->second.entry);
            } catch (const core::LoadError&) {
            }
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

}  // namespace big
