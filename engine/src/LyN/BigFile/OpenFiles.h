#pragma once

#include <filesystem>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "Gear/Core/Types.h"

namespace LyN::BigFile {

// An archive file kept open for `pread`s (thread safe: one descriptor, positional reads).
class OpenFile {
public:
    explicit OpenFile(const std::filesystem::path& path);  // throws core::LoadError
    ~OpenFile();
    OpenFile(const OpenFile&) = delete;
    OpenFile& operator=(const OpenFile&) = delete;

    std::vector<u8> read(u64 offset, size_t size) const;  // throws core::LoadError on a short read

private:
    int fd_;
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
