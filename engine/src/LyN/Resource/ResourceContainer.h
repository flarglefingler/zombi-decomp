#pragma once

#include <span>
#include <string>
#include <vector>

#include "Gear/Types.h"

// The container every resource file uses: 0x20-byte header, section 1 (data),
// section 2 (reference table). Format notes: tools/zombi/resource.py.
//   Ref       one row of the reference table (key, flags, role).
//   Resource  a whole resource file split into its tag, version, data section and reference table.
//   Reader    a bounds-checked sequential reader over a section (little-endian scalars and strings).
// Was: resource.h / resource.cpp. Hub header: included all over the engine, keep it small.
namespace LyN::Resource {

constexpr u32 kRefUnresolved = 0x10000000;

struct Ref {
    u32 key = 0;
    u32 flags = 0;
    u32 role = 0;  // byte offset of the key inside section 1, or (for .obj) a component class ID

    bool resolvedByLoader() const { return (flags & kRefUnresolved) == 0; }
};

class Resource {
public:
    // Takes ownership of the whole file. Throws core::LoadError.
    explicit Resource(std::vector<u8> file);

    const std::string& tag() const { return tag_; }
    u32 version() const { return version_; }
    std::span<const u8> data() const { return {bytes_.data() + dataOffset_, dataSize_}; }

    // The file from the data section's start to its end, the bytes after the sections included: a loader that
    // reads the stream through, as the exe's serializers do, sees them (240 shipped `.oli` files hold their last
    // languages' strings there, past the size their header gives the data section)
    std::span<const u8> stream() const { return {bytes_.data() + dataOffset_, bytes_.size() - dataOffset_}; }
    const std::vector<Ref>& refs() const { return refs_; }

    // Throws unless the tag matches.
    void expectTag(const char* tag) const;

    // The key the reference table gives for the key stored at `dataOffset` in section 1 (a
    // reference with flag 0x10000000 whose role is that offset), else `stored`. The table is
    // what the loaders resolve through (big::RefSerializer).
    u32 keyAt(size_t dataOffset, u32 stored) const;

private:
    std::vector<u8> bytes_;
    size_t dataOffset_ = 0;
    size_t dataSize_ = 0;
    std::string tag_;
    u32 version_ = 0;
    std::vector<Ref> refs_;
};

// Bounds-checked sequential reader over a section. Throws core::LoadError on overrun.
class Reader {
public:
    explicit Reader(std::span<const u8> data) : data_(data) {}

    u8 readU8() { return *take(1); }
    u16 readU16() { return Gear::readU16(take(2)); }
    u32 readU32() { return Gear::readU32(take(4)); }
    f32 readF32() { return Gear::readF32(take(4)); }
    std::string readString();  // u32 length + bytes, cut at the first NUL
    std::string readFixedString(size_t size);
    void skip(size_t n) { take(n); }
    const u8* take(size_t n);

    size_t pos() const { return pos_; }
    size_t remaining() const { return data_.size() - pos_; }

private:
    std::span<const u8> data_;
    size_t pos_ = 0;
};

}  // namespace LyN::Resource
