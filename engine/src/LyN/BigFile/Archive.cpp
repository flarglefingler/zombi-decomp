#include "BigFile/Archive.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#undef near  // (windows.h's empty macros: the engine has members of those names)
#undef far
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include "BigFile/ChunkCache.h"
#include "BigFile/Lzo.h"
#include "Gear/Core/Portable.h"
#include "Gear/Types.h"
#include "Gear/Logging/Log.h"

// The archive code of the engine: Archive reads a .bfz's file table and chunk table and returns files (whole or in
// part) through the shared chunk cache, Library indexes every archive of a Data directory by key, OpenFile and
// OpenFiles keep the archive files open for positional reads.
// Was: Archive.cpp (Archive, Library), OpenFiles.cpp (OpenFile, OpenFiles).
// Format notes: tools/zombi/bfz.py.

namespace LyN::BigFile {

namespace {

// The .bfz header (0x70 bytes at the start of the archive file): the offsets of the fields read here
constexpr size_t kHeaderBytes = 0x70;             // the part of the file read to parse the header
constexpr size_t kHeaderBlockCountOffset = 0x20;  // u32: the number of chunk table blocks
constexpr size_t kHeaderFilesOffset = 0x28;       // u64: where the file table starts in the archive file
constexpr size_t kHeaderChunksOffset = 0x38;      // u64: where the first chunk table block starts
constexpr size_t kHeaderFileCountOffset = 0x40;   // u32: the number of files
constexpr size_t kHeaderChunkCountOffset = 0x54;  // u32: the archive's chunk count

// The file table (at the files offset + its 16 byte header): all the rows first, then all the name slots
constexpr size_t kFileTableHeaderBytes = 16;
constexpr size_t kFileRowBytes = 24;         // u64 offset (+0), u64 size (+8), u32 key (+16), padding
constexpr size_t kFileSizeOffset = 8;        // in a file row
constexpr size_t kFileKeyOffset = 16;        // in a file row
constexpr size_t kFileNameBytes = 0x60;      // one name slot of the names area
constexpr size_t kFileNameMaxLength = 0x40;  // a name is cut at its first NUL or after this many bytes

// The chunk table blocks (0xC1BCE0): a block header {u32 rows, pad, u64 the next block's offset}, then the rows
constexpr size_t kBlockHeaderBytes = 16;
constexpr size_t kBlockNextOffset = 8;  // in the block header

// A chunk row: u64 unpacked offset (+0), u64 file offset (+8), u32 size (+24), u32 packed size (+28)
constexpr size_t kChunkRowBytes = 32;
constexpr size_t kChunkFileOffsetOffset = 8;
constexpr size_t kChunkSizeOffset = 24;
constexpr size_t kChunkPackedSizeOffset = 28;

constexpr u32 kUnusedChunkRow = 0xF8F8F8F8;  // the `size` an unused row of a block carries

std::atomic<u64> nextArchiveId{1};

}  // namespace

Archive::Archive(std::filesystem::path path) : id_(nextArchiveId++), path_(std::move(path)) {
    const std::shared_ptr<const OpenFile> file = OpenFiles::shared().get(path_);
    const OpenFile& openFile = *file;
    std::vector<u8> header = openFile.read(0, kHeaderBytes);

    if (std::memcmp(header.data(), "ABE\0", 4) != 0) throw Gear::LoadError(path_.string() + ": bad magic");

    u64 filesOffset = Gear::readU64(&header[kHeaderFilesOffset]);
    u64 chunksOffset = Gear::readU64(&header[kHeaderChunksOffset]);
    u32 fileCount = Gear::readU32(&header[kHeaderFileCountOffset]);

    // The file table: fileCount rows, then fileCount name slots
    std::vector<u8> table =
        openFile.read(filesOffset + kFileTableHeaderBytes, size_t(fileCount) * (kFileRowBytes + kFileNameBytes));
    entries_.resize(fileCount);
    for (u32 i = 0; i < fileCount; i++) {
        const u8* row = &table[size_t(i) * kFileRowBytes];
        const u8* name = &table[size_t(fileCount) * kFileRowBytes + size_t(i) * kFileNameBytes];
        Entry& entry = entries_[i];

        entry.offset = Gear::readU64(row);
        entry.size = Gear::readU64(row + kFileSizeOffset);
        entry.key = Gear::readU32(row + kFileKeyOffset);
        entry.name.assign(reinterpret_cast<const char*>(name),
                          strnlen(reinterpret_cast<const char*>(name), kFileNameMaxLength));
    }

    // The chunk table is a chain of blocks (0xC1BCE0): header +0x20 blocks from +0x38, each
    // {u32 rows, pad, u64 the next block's offset} and its rows, of which only as many are taken
    // as the archive's chunk count (+0x54) leaves. One block in 513 archives, two in 18 (their
    // second block maps the files the first doesn't: the .nav of four Safe House and Ravens Flat
    // mission worlds among them).
    const u32 blocks = Gear::readU32(&header[kHeaderBlockCountOffset]);
    const u32 chunkCount = Gear::readU32(&header[kHeaderChunkCountOffset]);
    u64 blockOffset = chunksOffset;
    u32 taken = 0;

    for (u32 block = 0; block < blocks; block++) {
        std::vector<u8> blockHeader = openFile.read(blockOffset, kBlockHeaderBytes);
        const u32 rows = Gear::readU32(blockHeader.data());
        std::vector<u8> chunkTable = openFile.read(blockOffset + kBlockHeaderBytes, size_t(rows) * kChunkRowBytes);
        const u32 use = std::min(rows, chunkCount - std::min(chunkCount, taken));

        for (u32 i = 0; i < use; i++) {
            const u8* row = &chunkTable[size_t(i) * kChunkRowBytes];
            Chunk chunk;
            chunk.unpackedOffset = Gear::readU64(row);
            chunk.fileOffset = Gear::readU64(row + kChunkFileOffsetOffset);
            chunk.size = Gear::readU32(row + kChunkSizeOffset);
            chunk.packedSize = Gear::readU32(row + kChunkPackedSizeOffset);
            if (chunk.size == kUnusedChunkRow) continue;
            chunks_.push_back(chunk);
        }

        taken += use;
        blockOffset = Gear::readU64(blockHeader.data() + kBlockNextOffset);
    }

    std::sort(chunks_.begin(), chunks_.end(),
              [](const Chunk& first, const Chunk& second) { return first.unpackedOffset < second.unpackedOffset; });
}

Archive::~Archive() { ChunkCache::shared().forget(id_); }

// The chunk's packed bytes, read from the archive's (kept open) file, and their LZO decode. Runs on
// whichever thread the shared cache gives it, and holds nothing of the archive but a copy of what it needs.
std::function<std::shared_ptr<const std::vector<u8>>()> Archive::chunkDecoder(const Chunk& chunk) const {
    return [path = path_, chunk] {
        std::vector<u8> packed = OpenFiles::shared().get(path)->read(chunk.fileOffset, chunk.packedSize);
        auto data = std::make_shared<std::vector<u8>>(chunk.size);
        long decodedSize = lzo1xDecompress(packed.data(), packed.size(), data->data(), data->size());

        if (decodedSize != long(chunk.size)) {
            throw Gear::LoadError(Gear::format("%s: bad LZO chunk at 0x%llx", Gear::printable(path.filename()).c_str(),
                                               (unsigned long long)chunk.fileOffset));
        }

        return std::shared_ptr<const std::vector<u8>>(std::move(data));
    };
}

std::shared_ptr<const std::vector<u8>> Archive::chunkData(const Chunk& chunk) const {
    return ChunkCache::shared().get({id_, chunk.unpackedOffset}, chunkDecoder(chunk));
}

void Archive::readAhead(const Entry& entry, u64 offset) const {
    if (offset >= entry.size) return;
    const u64 pos = entry.offset + offset;
    auto next = std::upper_bound(chunks_.begin(), chunks_.end(), pos,
                                 [](u64 value, const Chunk& chunk) { return value < chunk.unpackedOffset; });
    if (next == chunks_.begin()) return;
    const auto& chunk = *std::prev(next);
    if (pos < chunk.unpackedOffset + chunk.size)
        ChunkCache::shared().request({id_, chunk.unpackedOffset}, chunkDecoder(chunk));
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
    for (const Chunk& chunk : chunks_) {
        u64 chunkEnd = chunk.unpackedOffset + chunk.size;
        if (chunkEnd <= covered || chunk.unpackedOffset >= end) continue;
        if (chunk.unpackedOffset > covered) break;
        covering.push_back(&chunk);
        covered = std::min(end, chunkEnd);
        if (covered == end) break;
    }

    if (covered != end) {
        throw Gear::LoadError(Gear::format("%s: %s not mapped by the chunk table",
                                           Gear::printable(path_.filename()).c_str(), entry.name.c_str()));
    }

    // A file over several chunks has them decoded side by side on the cache's workers
    std::vector<std::shared_future<ChunkCache::Data>> pending;
    if (covering.size() > 1) {
        for (const Chunk* chunk : covering) {
            pending.push_back(ChunkCache::shared().request({id_, chunk->unpackedOffset}, chunkDecoder(*chunk)));
        }
    }

    for (size_t i = 0; i < covering.size(); i++) {
        const Chunk& chunk = *covering[i];
        const ChunkCache::Data data = pending.empty() ? chunkData(chunk) : pending[i].get();
        u64 take = std::min(end, chunk.unpackedOffset + chunk.size) - pos;
        const u8* src = data->data() + (pos - chunk.unpackedOffset);

        out.insert(out.end(), src, src + take);
        pos += take;
    }

    return out;
}

Library::Library(const std::filesystem::path& dataDir) {
    std::vector<std::filesystem::path> paths;
    for (const auto& dirEntry : std::filesystem::directory_iterator(dataDir)) {
        if (dirEntry.path().extension() == ".bfz") paths.push_back(dirEntry.path());
    }

    std::sort(paths.begin(), paths.end());
    for (const auto& path : paths) {
        try {
            archives_.push_back(std::make_unique<Archive>(path));
        } catch (const Gear::LoadError& error) {
            Gear::logCoded("BIGfile", Gear::Severity::Warning, 9001, "skipping archive: %s", error.what());
        }
    }

    for (const auto& archive : archives_) {
        for (const Entry& entry : archive->entries()) {
            // The first archive wins; copies are identical, and the rest are kept as fallbacks.
            if (!index_.emplace(entry.key, Location{archive.get(), &entry}).second) {
                otherCopies_.emplace(entry.key, Location{archive.get(), &entry});
            }
        }
    }
}

std::optional<Library::Location> Library::find(u32 key) const {
    auto it = index_.find(key);
    if (it == index_.end()) return std::nullopt;
    return it->second;
}

std::optional<std::vector<u8>> Library::read(u32 key) const {
    auto location = find(key);
    if (!location) return std::nullopt;
    try {
        return location->archive->read(*location->entry);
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
    auto location = find(key);
    return location ? location->entry->name : std::string();
}

u32 Library::keyByName(std::string_view name) const {
    auto lower = [](std::string_view in) {
        std::string out(in);
        for (char& c : out) c = char(std::tolower(u8(c)));
        return out;
    };

    std::call_once(namesOnce_, [&] {
        for (const auto& archive : archives_) {
            for (const Entry& entry : archive->entries()) keysByName_.try_emplace(lower(entry.name), entry.key);
        }
    });

    auto it = keysByName_.find(lower(name));
    return it == keysByName_.end() ? 0 : it->second;
}

#ifdef _WIN32

// Windows: the file opened for reading by CreateFileW (the path as UTF-16, so any folder name opens), shared with other readers;
// read() is ReadFile with the offset in an OVERLAPPED on a handle that is not overlapped: the read happens at that offset
// whatever the file pointer is, so any number of threads read one handle (the system serialises the calls on it).
OpenFile::OpenFile(const std::filesystem::path& path)
    : handle_(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS, nullptr)) {
    if (handle_ == INVALID_HANDLE_VALUE) throw Gear::LoadError("can't open " + path.string());
}

OpenFile::~OpenFile() {
    if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
}

std::vector<u8> OpenFile::read(u64 offset, size_t size) const {
    // ReadFile takes a 32-bit count: a read of a gigabyte or more goes in pieces
    constexpr size_t kPieceLimit = size_t(1) << 30;

    std::vector<u8> bytes(size);
    size_t done = 0;
    while (done < size) {
        OVERLAPPED position{};
        position.Offset = DWORD((offset + done) & 0xFFFFFFFFull);
        position.OffsetHigh = DWORD((offset + done) >> 32);
        DWORD bytesRead = 0;
        const DWORD wanted = DWORD(std::min(size - done, kPieceLimit));
        if (!ReadFile(handle_, bytes.data() + done, wanted, &bytesRead, &position) || bytesRead == 0)
            throw Gear::LoadError("short read");

        done += bytesRead;
    }

    return bytes;
}

#else

OpenFile::OpenFile(const std::filesystem::path& path) : fd_(::open(path.c_str(), O_RDONLY)) {
    if (fd_ < 0) throw Gear::LoadError("can't open " + path.string());
}

OpenFile::~OpenFile() {
    if (fd_ >= 0) ::close(fd_);
}

std::vector<u8> OpenFile::read(u64 offset, size_t size) const {
    std::vector<u8> bytes(size);
    size_t done = 0;
    while (done < size) {
        ssize_t bytesRead = ::pread(fd_, bytes.data() + done, size - done, off_t(offset + done));
        if (bytesRead <= 0) throw Gear::LoadError("short read");
        done += size_t(bytesRead);
    }

    return bytes;
}

#endif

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
