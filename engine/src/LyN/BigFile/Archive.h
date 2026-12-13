#pragma once

#include <filesystem>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Gear/Types.h"

// The game's data archives (.bfz, magic "ABE") and the way they are read.
//   Entry     one file of an archive: its 32-bit key, name, and where its bytes lie.
//   Archive   one .bfz: its file table and its chunk table (LZO blocks, decoded through the shared cache in
//             BigFile/ChunkCache.h); `read` returns a whole file or a part of it.
//   Library   every archive of a Data directory, indexed by key (the first archive's copy wins; the others
//             are kept as fallbacks for a copy that cannot be read).
//   OpenFile  one archive file kept open for positional reads (thread safe).
//   OpenFiles the process's pool of open archive files (the 96 most recently used stay open).
// Was: Archive.h / Archive.cpp (Entry, Archive, Library), OpenFiles.h / OpenFiles.cpp (OpenFile, OpenFiles).
// Format notes: tools/zombi/bfz.py. Hub header: included all over the engine, keep it small.

namespace LyN::BigFile {

// .bfz archives (magic "ABE"). Format notes: tools/zombi/bfz.py.
// Files are identified by 32-bit keys, never by name (names aren't unique).
struct Entry {
    u32 key = 0;
    std::string name;
    u64 offset = 0;  // in the archive's unpacked address space
    u64 size = 0;
};

class Archive {
public:
    explicit Archive(std::filesystem::path path);  // throws core::LoadError
    ~Archive();
    Archive(const Archive&) = delete;
    Archive& operator=(const Archive&) = delete;

    // Names this archive's chunks in the shared cache (BigFile/ChunkCache.h); never reused in a run
    u64 id() const { return id_; }

    const std::filesystem::path& path() const { return path_; }
    const std::vector<Entry>& entries() const { return entries_; }

    // Queue the chunk containing the next byte of a streaming read.
    void readAhead(const Entry& entry, u64 offset) const;

    // Throws core::LoadError (a file the chunk table doesn't map: none in the shipped data).
    std::vector<u8> read(const Entry& entry) const;

    // Part of a file: `size` bytes from `offset` (clamped to the file). Used to stream sounds
    // from the SndStream archives without unpacking the whole file.
    std::vector<u8> read(const Entry& entry, u64 offset, u64 size) const;

private:
    struct Chunk {
        u64 unpackedOffset = 0;
        u64 fileOffset = 0;
        u32 size = 0;
        u32 packedSize = 0;
    };

    std::shared_ptr<const std::vector<u8>> chunkData(const Chunk& chunk) const;

    // How a chunk is read and decoded (the LZO block, BigFile/Lzo.h); the shared cache runs it
    std::function<std::shared_ptr<const std::vector<u8>>()> chunkDecoder(const Chunk& chunk) const;

    u64 id_;
    std::filesystem::path path_;
    std::vector<Entry> entries_;
    std::vector<Chunk> chunks_;  // sorted by unpackedOffset
};

// Every archive in a Data directory, indexed by key.
class Library {
public:
    explicit Library(const std::filesystem::path& dataDir);

    struct Location {
        const Archive* archive;
        const Entry* entry;
    };

    std::optional<Location> find(u32 key) const;

    // nullopt if the key isn't in any archive. A copy that can't be read (a chunk table that
    // doesn't map it: none in the shipped data since the chained blocks are followed) is read
    // from another archive's copy.
    std::optional<std::vector<u8>> read(u32 key) const;
    std::string nameOf(u32 key) const;  // "" if unknown

    // The key of the file with this exact name (case-insensitive, extension included), 0 if none.
    // The first archive's copy wins, like find().
    u32 keyByName(std::string_view name) const;

    size_t archiveCount() const { return archives_.size(); }
    const std::vector<std::unique_ptr<Archive>>& archives() const { return archives_; }
    size_t keyCount() const { return index_.size(); }

private:
    std::vector<std::unique_ptr<Archive>> archives_;
    std::unordered_map<u32, Location> index_;
    std::unordered_multimap<u32, Location> otherCopies_;  // the same key in later archives
    mutable std::once_flag namesOnce_;
    mutable std::unordered_map<std::string, u32> keysByName_;  // lower-case name -> key
};

// An archive file kept open for `pread`s (thread safe: one descriptor, positional reads).
class OpenFile {
public:
    explicit OpenFile(const std::filesystem::path& path);  // throws core::LoadError
    ~OpenFile();
    OpenFile(const OpenFile&) = delete;
    OpenFile& operator=(const OpenFile&) = delete;

    std::vector<u8> read(u64 offset, size_t size) const;  // throws core::LoadError on a short read

private:
#ifdef _WIN32
    void* handle_;  // the file's HANDLE (CreateFileW; reads by ReadFile with an offset)
#else
    int fd_;
#endif
};

// The process's open archive files. There are 531 archives, more than the default descriptor limit
// (256), so the most recently used `kCapacity` stay open and the least recent are closed (once the
// reads that hold them are done). Before this every chunk read opened and closed its file.
class OpenFiles {
public:
    static OpenFiles& shared();

    std::shared_ptr<const OpenFile> get(const std::filesystem::path& path);  // throws core::LoadError

private:
    static constexpr size_t kCapacity = 96;

    using Recent = std::list<std::pair<std::string, std::shared_ptr<const OpenFile>>>;
    std::mutex mutex_;
    Recent recent_;  // front: the latest
    std::unordered_map<std::string, Recent::iterator> byPath_;
};

}  // namespace LyN::BigFile
