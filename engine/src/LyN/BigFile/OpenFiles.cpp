#include "BigFile/OpenFiles.h"

#include <fcntl.h>
#include <unistd.h>

#include "Gear/Logging/Log.h"

namespace LyN::BigFile {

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
