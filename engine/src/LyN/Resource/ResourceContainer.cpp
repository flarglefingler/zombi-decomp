#include "Resource/ResourceContainer.h"

#include <cstring>

// The resource container code: Resource splits a whole resource file into its header fields, its data section and
// its reference table (and checks the sizes), Reader walks a section with bounds checks.
// Was: resource.cpp.
// Format notes: tools/zombi/resource.py.

namespace LyN::Resource {

namespace {

// The 0x20-byte header: {u32 section 1 size, u32 section 1 size again, u32 section 2 size, ..., tag, version}
constexpr size_t kHeaderSize = 0x20;
constexpr size_t kHeaderSizeCopyOffset = 4;    // the section 1 size, written twice (they must agree)
constexpr size_t kHeaderRefBytesOffset = 8;    // the size of section 2, the reference table
constexpr size_t kHeaderTagOffset = 0x14;      // the 4-character tag of the resource's kind
constexpr size_t kHeaderTagLength = 4;         // (cut at the first NUL)
constexpr size_t kHeaderVersionOffset = 0x18;  // u32

// A row of the reference table (section 2): {u32 key, u32 flags, u32 role}
constexpr u32 kRefRowBytes = 12;
constexpr u32 kRefFlagsOffset = 4;
constexpr u32 kRefRoleOffset = 8;

}  // namespace

Resource::Resource(std::vector<u8> file) : bytes_(std::move(file)) {
    if (bytes_.size() < kHeaderSize) throw Gear::LoadError("file shorter than a resource header");
    const u8* header = bytes_.data();
    u32 dataSizeFirst = Gear::readU32(header);
    u32 dataSizeSecond = Gear::readU32(header + kHeaderSizeCopyOffset);
    u32 refTableSize = Gear::readU32(header + kHeaderRefBytesOffset);

    tag_.assign(reinterpret_cast<const char*>(header + kHeaderTagOffset),
                strnlen(reinterpret_cast<const char*>(header + kHeaderTagOffset), kHeaderTagLength));
    version_ = Gear::readU32(header + kHeaderVersionOffset);

    // Bytes after the two sections are allowed: the game reads a resource by its header's sizes
    // (1,661 shipped files carry spare bytes: .oli mostly, three curves, two sound sets, two .mat)
    if (dataSizeFirst != dataSizeSecond || kHeaderSize + u64(dataSizeFirst) + refTableSize > bytes_.size() ||
        refTableSize % kRefRowBytes != 0) {
        throw Gear::LoadError(Gear::format("%s: inconsistent resource sizes", tag_.c_str()));
    }

    dataOffset_ = kHeaderSize;
    dataSize_ = dataSizeFirst;
    const u8* refTable = header + kHeaderSize + dataSizeFirst;
    refs_.reserve(refTableSize / kRefRowBytes);
    for (u32 i = 0; i < refTableSize; i += kRefRowBytes) {
        refs_.push_back({Gear::readU32(refTable + i), Gear::readU32(refTable + i + kRefFlagsOffset),
                         Gear::readU32(refTable + i + kRefRoleOffset)});
    }
}

void Resource::expectTag(const char* tag) const {
    if (tag_ != tag) throw Gear::LoadError(Gear::format("expected %s, got %s", tag, tag_.c_str()));
}

u32 Resource::keyAt(size_t dataOffset, u32 stored) const {
    for (const Ref& ref : refs_) {
        if (!ref.resolvedByLoader() && ref.role == dataOffset) return ref.key;
    }

    return stored;
}

const u8* Reader::take(size_t byteCount) {
    if (byteCount > remaining()) throw Gear::LoadError("read past the end of a resource section");
    const u8* bytes = data_.data() + pos_;
    pos_ += byteCount;
    return bytes;
}

std::string Reader::readString() {
    u32 length = readU32();
    return readFixedString(length);
}

std::string Reader::readFixedString(size_t size) {
    const char* text = reinterpret_cast<const char*>(take(size));
    return std::string(text, strnlen(text, size));
}

}  // namespace LyN::Resource
