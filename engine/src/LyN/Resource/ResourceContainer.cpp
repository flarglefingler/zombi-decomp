#include "Resource/ResourceContainer.h"

#include <cstring>

namespace LyN::Resource {

namespace {
constexpr size_t kHeaderSize = 0x20;
}

Resource::Resource(std::vector<u8> file) : bytes_(std::move(file)) {
    if (bytes_.size() < kHeaderSize) throw Gear::LoadError("file shorter than a resource header");
    const u8* h = bytes_.data();
    u32 size1 = Gear::readU32(h);
    u32 size1b = Gear::readU32(h + 4);
    u32 size2 = Gear::readU32(h + 8);

    tag_.assign(reinterpret_cast<const char*>(h + 0x14), strnlen(reinterpret_cast<const char*>(h + 0x14), 4));
    version_ = Gear::readU32(h + 0x18);

    // Bytes after the two sections are allowed: the game reads a resource by its header's sizes
    // (1,661 shipped files carry spare bytes: .oli mostly, three curves, two sound sets, two .mat)
    if (size1 != size1b || kHeaderSize + u64(size1) + size2 > bytes_.size() || size2 % 12 != 0) {
        throw Gear::LoadError(Gear::format("%s: inconsistent resource sizes", tag_.c_str()));
    }

    dataOffset_ = kHeaderSize;
    dataSize_ = size1;
    const u8* refs = h + kHeaderSize + size1;
    refs_.reserve(size2 / 12);
    for (u32 i = 0; i < size2; i += 12) {
        refs_.push_back({Gear::readU32(refs + i), Gear::readU32(refs + i + 4), Gear::readU32(refs + i + 8)});
    }
}

void Resource::expectTag(const char* tag) const {
    if (tag_ != tag) throw Gear::LoadError(Gear::format("expected %s, got %s", tag, tag_.c_str()));
}

u32 Resource::keyAt(size_t dataOffset, u32 stored) const {
    for (const Ref& r : refs_) {
        if (!r.resolvedByLoader() && r.role == dataOffset) return r.key;
    }

    return stored;
}

const u8* Reader::take(size_t n) {
    if (n > remaining()) throw Gear::LoadError("read past the end of a resource section");
    const u8* p = data_.data() + pos_;
    pos_ += n;
    return p;
}

std::string Reader::readString() {
    u32 n = readU32();
    return readFixedString(n);
}

std::string Reader::readFixedString(size_t size) {
    const char* p = reinterpret_cast<const char*>(take(size));
    return std::string(p, strnlen(p, size));
}

}  // namespace LyN::Resource
