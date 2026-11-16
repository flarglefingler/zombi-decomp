#include "Reflection/NodeStream.h"

#include <algorithm>

#include "Gear/Core/Bytes.h"
#include "Gear/Logging/Log.h"

namespace LyN::Reflection {
namespace {

void put(std::vector<u8>& bytes, u32 value) {
    for (u32 b = 0; b < 4; ++b) bytes.push_back(u8(value >> (b * 8)));
}

void write(std::vector<u8>& bytes, const ::reflx::Node& node) {
    const bool container = node.isStruct() || node.isArray();
    std::vector<u8> body;
    if (node.isArray()) {
        const u32 count = u32(node.children.empty() ? node.elements.size() : node.children.size());
        put(body, 0);  // 0xBB3070 / 0xBB31B0: index, arraySize, dimension, dimension size
        put(body, count);
        body.push_back(1);
        put(body, count);
        if (node.children.empty()) body.insert(body.end(), node.value.begin(), node.value.end());
    }

    for (const ::reflx::Node& child : node.children) write(body, child);
    put(bytes, node.hash);
    put(bytes, u32(node.type) | (u32(node.flags) << 8) | (u32(node.attributes) << 16));
    put(bytes, container ? 0x80000000u | u32(body.size()) : u32(node.value.size()));
    if (container) {
        put(bytes, u32(node.children.size()));
        bytes.insert(bytes.end(), body.begin(), body.end());
    } else {
        bytes.insert(bytes.end(), node.value.begin(), node.value.end());
    }
}

::reflx::Node read(std::span<const u8> bytes, size_t& cursor, u32 depth) {
    if (depth > 128 || bytes.size() - cursor < 12) throw Gear::LoadError("reflection: invalid node header");
    ::reflx::Node node;
    node.hash = Gear::readU32(bytes.data() + cursor);
    node.type = bytes[cursor + 4];
    node.flags = bytes[cursor + 5];
    node.attributes = Gear::readU16(bytes.data() + cursor + 6);
    const u32 size = Gear::readU32(bytes.data() + cursor + 8);
    cursor += 12;
    if (!(size & 0x80000000u)) {
        if (size > bytes.size() - cursor) throw Gear::LoadError("reflection: leaf exceeds stream");
        node.offset = cursor;
        node.value.assign(bytes.begin() + cursor, bytes.begin() + cursor + size);
        cursor += size;

        return node;
    }

    if (bytes.size() - cursor < 4) throw Gear::LoadError("reflection: missing child count");
    const u32 children = Gear::readU32(bytes.data() + cursor);
    cursor += 4;
    const u32 length = size & 0x7FFFFFFFu;
    if (length > bytes.size() - cursor || children > length / 12)
        throw Gear::LoadError("reflection: invalid container size");
    const size_t end = cursor + length;
    if (node.isArray()) {
        if (end - cursor < 13) throw Gear::LoadError("reflection: missing array header");
        std::copy_n(bytes.begin() + cursor, 13, node.arrayHeader.begin());
        const u32 count = Gear::readU32(bytes.data() + cursor + 4);
        const u32 dimension = bytes[cursor + 8];

        // The vector reader (0xBB2570) reads the dimension byte and then skips one 4-byte size whatever the
        // byte says, without comparing it with the count; the fixed arrays' reader (0xBB2200) skips one
        // size per dimension. The writers (0xBB31B0, 0xBB3070) give a vector one dimension of its count. A
        // vector an earlier host wrote empty has a dimension byte of 0 and its size word (the user's
        // shelter save's empty SequencerLD.details): read as retail reads it. More than one dimension is a
        // fixed multi-dimensional array, which no registered save record has.
        if (dimension > 1) throw Gear::LoadError("reflection: unsupported array dimensions");
        cursor += 13;
        if (children == 0) {
            if (count && (end - cursor) % count) throw Gear::LoadError("reflection: invalid array stride");
            node.elementSize = count ? (end - cursor) / count : 0;

            // Empty struct arrays have no packed elements.
            if (count > length && node.elementSize == 0) throw Gear::LoadError("reflection: invalid array count");
            for (u32 i = 0; i < count; ++i) node.elements.push_back(i * node.elementSize);
            node.value.assign(bytes.begin() + cursor, bytes.begin() + end);
            cursor = end;

            return node;
        }

        if (children != count) throw Gear::LoadError("reflection: invalid struct array count");
    }

    for (u32 i = 0; i < children; ++i) node.children.push_back(read(bytes.first(end), cursor, depth + 1));
    if (cursor != end) throw Gear::LoadError("reflection: container payload size mismatch");
    return node;
}
}  // namespace

std::vector<u8> streamWrite(const ::reflx::Node& root) {
    std::vector<u8> bytes;
    write(bytes, root);
    return bytes;
}

::reflx::Node streamRead(std::span<const u8> data) {
    size_t cursor = 0;
    ::reflx::Node root = read(data, cursor, 0);
    if (cursor != data.size()) throw Gear::LoadError("reflection: trailing stream bytes");
    return root;
}

}  // namespace LyN::Reflection
