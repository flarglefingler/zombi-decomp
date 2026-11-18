#include "Reflection/IdentifiableServices.h"

#include <algorithm>

#include "AiNative/Engine.h"
#include "Gear/Bytes.h"
#include "Gear/Logging/Log.h"

// IdentifiableServices: the engine's reflection service (construct a default record, write a record's fields
// selected by a mask, read a stream back into an existing record) and the byte stream of a reflection node tree.
// construct / writeClass / readClass walk the registered record's field descriptors (0xBB2570, 0xBB34A0,
// 0xBB14C0, 0xBB1FC0, 0xBB2200); streamWrite / streamRead turn a node tree into the stream's bytes and back
// (the leaves 0x701550 / 0x700BF0, the containers 0xBB3790 / 0xBB1A70), checking every size they read.
// Was: IdentifiableServices (the service), NodeStream (the node tree's byte stream).
// Specified by docs/formats/reflection.md and docs/player.md (the save records).

namespace LyN::Reflection {

namespace {

// Node types (Abi/ReflectionValue.h) and the byte size of each scalar's value.
constexpr u8 kTypeBool = 0x00;            // a bool (1 byte)
constexpr u8 kTypeOneByteScalar = 0x01;   // [I] a one-byte scalar between bool and u8 (untraced), 1 byte
constexpr u8 kTypeU8 = 0x02;              // a u8 (1 byte)
constexpr u8 kTypeTwoByteScalarA = 0x03;  // [I] a two-byte scalar (untraced), 2 bytes
constexpr u8 kTypeTwoByteScalarB = 0x04;  // [I] a two-byte scalar (untraced), 2 bytes
constexpr u8 kTypeI32 = 0x05;             // an i32 (4 bytes)
constexpr u8 kTypeU32 = 0x06;             // a u32 (4 bytes)
constexpr u8 kTypeF32 = 0x10;             // an f32 (4 bytes)
constexpr u8 kTypeStruct = 0x20;          // a struct (a record, or an element of a struct array)
constexpr u8 kTypeObjectKey = 0x27;       // a 4-byte key (Abi/ReflectionValue.h lists the object key as 0x28)
constexpr u8 kTypeVec3 = 0x30;            // three f32 (12 bytes)
constexpr u8 kTypeStringNarrow = 0x33;    // a string of 1-byte units
constexpr u8 kTypeStringWide = 0x34;      // a string of 2-byte units
constexpr u8 kTypeVec4 = 0x35;            // four f32 (16 bytes)
constexpr u32 kFirstNonIntegerType = 7;   // the scalar integer types are the ones below (0xBB1FC0 widens only them)

// A node's flags (Abi/ReflectionValue.h).
constexpr u8 kFlagField = 0x04;    // a field
constexpr u32 kFlagKindShift = 2;  // writeClass's `kind` (1 a field, 2 a root class) is the flag bit it names

// A field descriptor's type word: bits 0..7 the node type, 8..15 its flags, 16..31 its attributes
// (the field mask from bit 21); bits 10..19 the kind (below) and bits 0..9 the type again (0xBB1FC0).
constexpr u32 kByteMask = 0xFF;
constexpr u32 kDescriptorFlagsShift = 8;
constexpr u32 kDescriptorAttributesShift = 16;
constexpr u32 kDescriptorKindShift = 10;
constexpr u32 kDescriptorKindMask = 0x3FF;
constexpr u32 kDescriptorWideTypeMask = 0x3FF;
constexpr u32 kFieldMaskShift = 21;
constexpr u32 kFieldMaskBitDefault = 1;  // a field without attributes belongs to the mask's bit 0

// A descriptor's kind.
constexpr u32 kKindScalar = 1;      // one scalar (or one struct): the only kind 0xBB1FC0 widens
constexpr u32 kKindFixedArray = 4;  // [I] a fixed array: the descriptor's fixedCount elements (0xBB2200)
constexpr u32 kKindVector = 5;      // [I] a vector: its length comes from the stream (0xBB2570)

constexpr u32 kBitsPerByte = 8;

// The stream's node header (12 bytes): hash, type, flags, attributes, size.
constexpr size_t kNodeHeaderSize = 12;
constexpr size_t kNodeTypeOffset = 4;
constexpr size_t kNodeFlagsOffset = 5;
constexpr size_t kNodeAttributesOffset = 6;
constexpr size_t kNodeSizeOffset = 8;
constexpr u32 kContainerSizeFlag = 0x80000000u;  // a struct's or an array's size word: this bit, then the body's length
constexpr u32 kContainerLengthMask = 0x7FFFFFFFu;
constexpr size_t kChildCountSize = 4;  // a container's child count, before its body
constexpr u32 kMaxNodeDepth = 128;  // a stream nested deeper is invalid

// An array's header (13 bytes, kept as read): the index, the count (+4), the dimension byte (+8), the dimension's size.
constexpr size_t kArrayHeaderSize = 13;
constexpr size_t kArrayCountOffset = 4;
constexpr size_t kArrayDimensionOffset = 8;
constexpr u32 kMaxArrayDimensions = 1;  // one dimension (a vector's); a fixed multi-dimensional array is rejected

// A string's value: a 4-byte length (terminator included), then the units.
constexpr u32 kStringLengthPrefixSize = 4;

const ::reflx::Node* field(const ::reflx::Node& value, u32 hash) {
    for (const ::reflx::Node& child : value.children)
        if (child.hash == hash && !child.isBaseClass()) return &child;
    return nullptr;
}

u32 scalarSize(u32 type) {
    switch (type) {
        case kTypeBool:
        case kTypeOneByteScalar:
        case kTypeU8:
            return 1;
        case kTypeTwoByteScalarA:
        case kTypeTwoByteScalarB:
            return 2;
        case kTypeI32:
        case kTypeU32:
        case kTypeF32:
        case kTypeObjectKey:
            return 4;
        case kTypeVec3:
            return 12;
        case kTypeVec4:
            return 16;
        default:
            throw Gear::LoadError(Gear::format("reflection: unregistered scalar type %X", type));
    }
}

void resizeArray(::reflx::Node& node, size_t count, size_t stride) {
    node.elementSize = stride;
    node.value.resize(count * stride);
    node.elements.resize(count);
    for (size_t i = 0; i < count; ++i) node.elements[i] = i * stride;
    node.arrayHeader = {};
    node.arrayHeader[kArrayDimensionOffset] = 1;
}

bool included(u32 descriptor, u8 mask) {
    const u32 attributes = (descriptor >> kFieldMaskShift) & kByteMask;
    return (attributes == 0 && (mask & kFieldMaskBitDefault)) || (attributes & mask);
}

std::vector<u8> stringBytes(const ::reflx::Node& value) {
    // 0x707FE0 / 0x707540: length includes the terminator, even for a null string.
    const size_t stride = value.type == kTypeStringWide ? 2 : 1;  // the unit's bytes
    size_t units = 0;
    if (value.value.size() >= kStringLengthPrefixSize) {
        const size_t available = (value.value.size() - kStringLengthPrefixSize) / stride;
        const size_t length = std::min<size_t>(Gear::readU32(value.value.data()), available);
        while (units < length) {
            const size_t unitStart = kStringLengthPrefixSize + units * stride;
            if (value.value[unitStart] == 0 && (stride == 1 || value.value[unitStart + 1] == 0)) break;
            ++units;
        }
    }

    std::vector<u8> result(kStringLengthPrefixSize + (units + 1) * stride, 0);
    for (u32 b = 0; b < kStringLengthPrefixSize; ++b) result[b] = u8((units + 1) >> (b * kBitsPerByte));
    if (units)
        std::copy_n(value.value.begin() + kStringLengthPrefixSize, units * stride,
                    result.begin() + kStringLengthPrefixSize);

    return result;
}

// The node tree's byte stream.

void putU32(std::vector<u8>& bytes, u32 value) {
    for (u32 b = 0; b < 4; ++b) bytes.push_back(u8(value >> (b * kBitsPerByte)));
}

void writeNode(std::vector<u8>& bytes, const ::reflx::Node& node) {
    const bool container = node.isStruct() || node.isArray();
    std::vector<u8> body;
    if (node.isArray()) {
        const u32 count = u32(node.children.empty() ? node.elements.size() : node.children.size());
        putU32(body, 0);  // 0xBB3070 / 0xBB31B0: index, arraySize, dimension, dimension size
        putU32(body, count);
        body.push_back(1);
        putU32(body, count);
        if (node.children.empty()) body.insert(body.end(), node.value.begin(), node.value.end());
    }

    for (const ::reflx::Node& child : node.children) writeNode(body, child);

    putU32(bytes, node.hash);
    putU32(bytes, u32(node.type) | (u32(node.flags) << kDescriptorFlagsShift) |
                      (u32(node.attributes) << kDescriptorAttributesShift));
    putU32(bytes, container ? kContainerSizeFlag | u32(body.size()) : u32(node.value.size()));
    if (container) {
        putU32(bytes, u32(node.children.size()));
        bytes.insert(bytes.end(), body.begin(), body.end());
    } else {
        bytes.insert(bytes.end(), node.value.begin(), node.value.end());
    }
}

::reflx::Node readNode(std::span<const u8> bytes, size_t& cursor, u32 depth) {
    if (depth > kMaxNodeDepth || bytes.size() - cursor < kNodeHeaderSize)
        throw Gear::LoadError("reflection: invalid node header");

    ::reflx::Node node;
    node.hash = Gear::readU32(bytes.data() + cursor);
    node.type = bytes[cursor + kNodeTypeOffset];
    node.flags = bytes[cursor + kNodeFlagsOffset];
    node.attributes = Gear::readU16(bytes.data() + cursor + kNodeAttributesOffset);
    const u32 size = Gear::readU32(bytes.data() + cursor + kNodeSizeOffset);
    cursor += kNodeHeaderSize;

    // A leaf: its value's bytes follow.
    if (!(size & kContainerSizeFlag)) {
        if (size > bytes.size() - cursor) throw Gear::LoadError("reflection: leaf exceeds stream");
        node.offset = cursor;
        node.value.assign(bytes.begin() + cursor, bytes.begin() + cursor + size);
        cursor += size;

        return node;
    }

    // A container (a struct or an array): the child count, then the body.
    if (bytes.size() - cursor < kChildCountSize) throw Gear::LoadError("reflection: missing child count");
    const u32 children = Gear::readU32(bytes.data() + cursor);
    cursor += kChildCountSize;
    const u32 length = size & kContainerLengthMask;
    if (length > bytes.size() - cursor || children > length / kNodeHeaderSize)
        throw Gear::LoadError("reflection: invalid container size");
    const size_t end = cursor + length;
    if (node.isArray()) {
        if (end - cursor < kArrayHeaderSize) throw Gear::LoadError("reflection: missing array header");
        std::copy_n(bytes.begin() + cursor, kArrayHeaderSize, node.arrayHeader.begin());
        const u32 count = Gear::readU32(bytes.data() + cursor + kArrayCountOffset);
        const u32 dimension = bytes[cursor + kArrayDimensionOffset];

        // The vector reader (0xBB2570) reads the dimension byte and then skips one 4-byte size whatever the
        // byte says, without comparing it with the count; the fixed arrays' reader (0xBB2200) skips one
        // size per dimension. The writers (0xBB31B0, 0xBB3070) give a vector one dimension of its count. A
        // vector an earlier host wrote empty has a dimension byte of 0 and its size word (the user's
        // shelter save's empty SequencerLD.details): read as retail reads it. More than one dimension is a
        // fixed multi-dimensional array, which no registered save record has.
        if (dimension > kMaxArrayDimensions) throw Gear::LoadError("reflection: unsupported array dimensions");
        cursor += kArrayHeaderSize;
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

    for (u32 i = 0; i < children; ++i) node.children.push_back(readNode(bytes.first(end), cursor, depth + 1));
    if (cursor != end) throw Gear::LoadError("reflection: container payload size mismatch");
    return node;
}
}  // namespace

::reflx::Node IdentifiableServices::construct(u32 classHash) const {
    const auto* record = classes_.record(classHash);
    if (!record) throw Gear::LoadError(Gear::format("reflection: unregistered record %08X", classHash));

    ::reflx::Node value;
    value.hash = classHash;
    value.type = kTypeStruct;
    value.flags = kFlagField;
    value.attributes = 0;

    // 0xBB2570: zero storage before invoking a newly allocated element's constructor.
    for (const auto& descriptor : record->fields) {
        ::reflx::Node child;
        child.hash = descriptor.hash;
        child.type = descriptor.type & kByteMask;
        child.flags = (descriptor.type >> kDescriptorFlagsShift) & kByteMask;
        child.attributes = descriptor.type >> kDescriptorAttributesShift;
        const u32 kind = (descriptor.type >> kDescriptorKindShift) & kDescriptorKindMask;
        if (kind == kKindFixedArray || kind == kKindVector) {
            if (child.type == kTypeStruct) {
                for (u32 i = 0; i < descriptor.fixedCount; ++i)
                    child.children.push_back(construct(descriptor.classHash));
                child.arrayHeader[kArrayDimensionOffset] = 1;
            } else {
                resizeArray(child, kind == kKindFixedArray ? descriptor.fixedCount : 0, scalarSize(child.type));
            }
        } else if (child.type == kTypeStruct) {
            child.children.push_back(construct(descriptor.classHash));
        } else if (child.type == kTypeStringNarrow || child.type == kTypeStringWide) {
            child.value = stringBytes(child);
        } else {
            child.value.resize(scalarSize(child.type), 0);
        }

        value.children.push_back(std::move(child));
    }

    if (record->construct) record->construct(value);
    return value;
}

::reflx::Node IdentifiableServices::writeClass(const ::reflx::Node& value, u32 classHash, u32 kind, u8 mask) const {
    const auto* record = classes_.record(classHash);
    if (!record) throw Gear::LoadError(Gear::format("reflection: unregistered record %08X", classHash));

    ::reflx::Node output;
    output.hash = classHash;
    output.type = kTypeStruct;
    output.flags = u8(kind << kFlagKindShift);
    output.attributes = 0;
    const ::reflx::Node constructed = construct(classHash);

    // 0xBB34A0 walks the descriptor list, which registration prepends to.
    for (auto it = record->fields.rbegin(); it != record->fields.rend(); ++it) {
        const auto& descriptor = *it;
        if (!included(descriptor.type, mask)) continue;

        const ::reflx::Node* source = field(value, descriptor.hash);
        if (!source) source = field(constructed, descriptor.hash);

        ::reflx::Node outputField = *source;
        outputField.type = descriptor.type & kByteMask;
        outputField.flags = (descriptor.type >> kDescriptorFlagsShift) & kByteMask;
        outputField.attributes = descriptor.type >> kDescriptorAttributesShift;
        outputField.children.clear();
        if (outputField.type == kTypeStruct) {
            if (outputField.isArray()) {
                const size_t count = descriptor.fixedCount ? descriptor.fixedCount : source->children.size();
                for (size_t i = 0; i < count; ++i) {
                    const ::reflx::Node element =
                        i < source->children.size() ? source->children[i] : construct(descriptor.classHash);
                    outputField.children.push_back(writeClass(element, descriptor.classHash, 1, mask));
                }
            } else {
                const ::reflx::Node element =
                    source->children.empty() ? construct(descriptor.classHash) : source->children.front();
                outputField.children.push_back(writeClass(element, descriptor.classHash, 1, mask));
            }

            outputField.value.clear();
            outputField.elements.clear();
        } else if (outputField.isArray()) {
            const size_t count = descriptor.fixedCount ? descriptor.fixedCount : source->elements.size();
            resizeArray(outputField, count, scalarSize(outputField.type));
        } else if (outputField.type == kTypeStringNarrow || outputField.type == kTypeStringWide) {
            outputField.value = stringBytes(outputField);
        } else if (outputField.value.size() != scalarSize(outputField.type)) {
            throw Gear::LoadError(Gear::format("reflection: invalid scalar size for %s.%s", record->name.c_str(),
                                               descriptor.name.c_str()));
        }

        output.children.push_back(std::move(outputField));
    }

    return output;
}

std::vector<u8> IdentifiableServices::write(const ::reflx::Node& value, u32 classHash, u32 kind, u8 mask) const {
    return streamWrite(writeClass(value, classHash, kind, mask));
}

void IdentifiableServices::readClass(const ::reflx::Node& source, ::reflx::Node& target, u8 mask) const {
    // 0xBB14C0 skips unknown classes and fields. Existing values survive absent fields.
    const auto* record = classes_.record(source.hash);
    if (!record || source.hash != target.hash) return;

    for (const ::reflx::Node& input : source.children) {
        const u32 descriptor = u32(input.type) | (u32(input.flags) << kDescriptorFlagsShift) |
                               (u32(input.attributes) << kDescriptorAttributesShift);
        if (!included(descriptor, mask)) continue;

        const auto found = std::find_if(record->fields.begin(), record->fields.end(),
                                        [&](const auto& candidate) { return candidate.hash == input.hash; });
        if (found == record->fields.end()) continue;

        const auto& definition = *found;
        auto output = std::find_if(target.children.begin(), target.children.end(),
                                   [&](const ::reflx::Node& child) { return child.hash == input.hash; });

        if (output == target.children.end()) throw Gear::LoadError("reflection: unconstructed record");
        const u32 kind = (descriptor >> kDescriptorKindShift) & kDescriptorKindMask;
        if (kind != ((definition.type >> kDescriptorKindShift) & kDescriptorKindMask)) continue;

        const u32 type = definition.type & kDescriptorWideTypeMask;
        if (input.type != type) {
            // 0xBB1FC0 only widens scalar integer types. It zero-extends the source.
            if (kind != kKindScalar || type >= kFirstNonIntegerType || input.type > type || input.value.size() > 4)
                continue;

            u32 number = 0;
            for (size_t b = 0; b < input.value.size(); ++b) number |= u32(input.value[b]) << (b * kBitsPerByte);
            if (type == kTypeBool) number = number != 0;
            for (size_t b = 0; b < output->value.size(); ++b) output->value[b] = u8(number >> (b * kBitsPerByte));

            continue;
        }

        if (type == kTypeStruct) {
            const size_t count = input.isArray() ? input.children.size() : 1;

            // 0xBB2200: a fixed array reads the shared prefix and skips surplus
            // stream elements. A shorter stream leaves the destination tail intact.
            const size_t destinationCount = definition.fixedCount ? definition.fixedCount : count;
            if (destinationCount != output->children.size()) {
                output->children.clear();
                for (size_t i = 0; i < destinationCount; ++i)
                    output->children.push_back(construct(definition.classHash));
            }

            for (size_t i = 0; i < std::min(input.children.size(), output->children.size()); ++i)
                readClass(input.children[i], output->children[i], mask);
        } else if (input.isArray()) {
            const size_t count = definition.fixedCount ? definition.fixedCount : input.elements.size();
            const size_t stride = scalarSize(type);
            if (input.value.size() != input.elements.size() * stride)
                throw Gear::LoadError("reflection: scalar array size mismatch");

            resizeArray(*output, count, stride);
            std::copy_n(input.value.begin(), std::min(count, input.elements.size()) * stride, output->value.begin());
        } else if (type == kTypeStringNarrow || type == kTypeStringWide) {
            output->value = stringBytes(input);
        } else {
            if (input.value.size() != scalarSize(type)) throw Gear::LoadError("reflection: invalid scalar size");
            output->value = input.value;
        }
    }
}

void IdentifiableServices::read(const std::vector<u8>& stream, ::reflx::Node& value, u8 mask) const {
    const ::reflx::Node source = streamRead(stream);
    if (!value.hash) value = construct(source.hash);
    readClass(source, value, mask);
}

std::vector<u8> streamWrite(const ::reflx::Node& root) {
    std::vector<u8> bytes;
    writeNode(bytes, root);
    return bytes;
}

::reflx::Node streamRead(std::span<const u8> data) {
    size_t cursor = 0;
    ::reflx::Node root = readNode(data, cursor, 0);
    if (cursor != data.size()) throw Gear::LoadError("reflection: trailing stream bytes");
    return root;
}

}  // namespace LyN::Reflection
