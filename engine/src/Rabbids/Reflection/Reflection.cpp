#include "Rabbids/Reflection/Reflection.h"

#include <algorithm>
#include <cstring>
#include <span>
#include <string>

#include "Gear/Bytes.h"
#include "Gear/Logging/Log.h"

namespace reflx {

namespace {

// The name hash (gamecode 0x1000B040, docs/formats/reflection.md): per character c (signed),
// mixed = (hash * 61) ^ (c - 32) in 64 bits, hash = hi32(mixed) ^ lo32(mixed).
constexpr u64 kHashMultiplier = 61;
constexpr i64 kHashCharacterBias = 32;

// The tree's file header (docs/formats/reflection.md): "KUHC", a u32 0, then the root class node (its size and
// its child count are the two words at +8 and +12, as in any container node).
constexpr u32 kTreeHeaderSize = 16;
constexpr u32 kRootSizeOffset = 8;
constexpr u32 kRootCountOffset = 12;

// A node (docs/formats/reflection.md): u32 nameHash, u8 type, u8 flags, u16 attributes, u32 size, then the value's
// bytes (size bit 31 clear) or, for a container (bit 31 set), a u32 child count and the body.
constexpr u32 kNodeTypeOffset = 4;
constexpr u32 kNodeFlagsOffset = 5;
constexpr u32 kNodeAttributesOffset = 6;
constexpr u32 kNodeSizeOffset = 8;
constexpr u32 kNodeCountOffset = 12;        // a container's child count, after the size word
constexpr u32 kValueNodeHeaderSize = 12;    // where a value node's bytes start
constexpr u32 kContainerHeaderSize = 16;    // where a container's body starts (after its child count)
constexpr u32 kContainerBit = 0x80000000u;  // size bit 31: this node is a container
constexpr u32 kContainerSizeMask = 0x7FFFFFFFu;
constexpr u8 kFlagArray = 0x10;             // node flags: an array (the same bit as Node::isArray)

// An array's 13-byte header (u32 ?, u32 capacity, u8 ?, u32 count), then its packed elements or child nodes.
constexpr u32 kArrayHeaderSize = 13;
constexpr u32 kArrayCapacityOffset = 4;
constexpr u32 kArrayCountOffset = 9;

// A reference-table entry whose key is resolved through the data (Abi/Reflection.h, Reference::flags).
constexpr u32 kReferenceKeyInData = 0x10000000u;

// Node types (docs/formats/reflection.md; the byte after the name hash).
constexpr u8 kTypeSaveKey = 0x27;    // the DLL's key type in the save stream (T276, docs/deviations.md)
constexpr u8 kTypeObjectKey = 0x28;  // an object key
constexpr u8 kTypeCurveKey = 0x31;   // a .crv key
constexpr u8 kTypeString8 = 0x33;    // a string of single bytes
constexpr u8 kTypeString16 = 0x34;   // a string of UTF-16LE code units

// Sizes of the values the typed readers take (bytes).
constexpr u32 kWordBytes = 4;   // an f32, an i32 or a key
constexpr u32 kVec3Bytes = 12;  // three f32
constexpr u32 kVec4Bytes = 16;  // four f32
constexpr u32 kMat4Bytes = 64;  // sixteen f32
constexpr u32 kUtf16UnitBytes = 2;

// A string value: a u32 code-unit count, then that many bytes (type 0x33) or UTF-16LE units (type 0x34), the
// terminating zero included. UTF-16 is read to UTF-8 (surrogate pairs joined).
constexpr u32 kHighSurrogateFirst = 0xD800;
constexpr u32 kHighSurrogateLast = 0xDBFF;
constexpr u32 kLowSurrogateFirst = 0xDC00;
constexpr u32 kLowSurrogateLast = 0xDFFF;
constexpr u32 kSurrogatePayloadBits = 10;
constexpr u32 kSupplementaryPlaneBase = 0x10000;  // the first code point a surrogate pair holds

// UTF-8: the code point ranges of 1 to 4 bytes, the lead-byte markers and the 6-bit payload of a continuation byte.
constexpr u32 kUtf8OneByteLimit = 0x80;
constexpr u32 kUtf8TwoByteLimit = 0x800;
constexpr u32 kUtf8ThreeByteLimit = 0x10000;
constexpr u32 kUtf8TwoByteLead = 0xC0;
constexpr u32 kUtf8ThreeByteLead = 0xE0;
constexpr u32 kUtf8FourByteLead = 0xF0;
constexpr u32 kUtf8Continuation = 0x80;
constexpr u32 kUtf8PayloadMask = 0x3F;

// Log codes of this reader (Gear::logCoded, tag "Rabbids", severity warning).
constexpr int kLogBufferParseFailed = 9002;
constexpr int kLogDefaultsParseFailed = 9010;

}  // namespace

u32 hashName(std::string_view name) {
    u32 hash = 0;
    for (char character : name) {
        const u64 mixed =
            (u64(hash) * kHashMultiplier) ^ u64(i64(static_cast<signed char>(character)) - kHashCharacterBias);
        hash = u32(mixed >> 32) ^ u32(mixed);
    }

    return hash;
}

namespace {

// One string value at `position` of `bytes` (its u32 code-unit count first), as UTF-8; nothing for another type
// or one that runs past the data.
std::optional<std::string> stringValue(const std::vector<u8>& bytes, u8 type, size_t position) {
    if (position + kWordBytes > bytes.size() || (type != kTypeString8 && type != kTypeString16)) return std::nullopt;
    const u32 units = Gear::readU32(bytes.data() + position);
    position += kWordBytes;
    const size_t stride = type == kTypeString16 ? kUtf16UnitBytes : 1;
    if (units > (bytes.size() - position) / stride) return std::nullopt;
    std::string out;
    for (u32 j = 0; j < units; ++j) {
        if (type == kTypeString8) {
            if (!bytes[position + j]) break;
            out.push_back(char(bytes[position + j]));
            continue;
        }

        u32 codePoint = Gear::readU16(bytes.data() + position + j * kUtf16UnitBytes);
        if (!codePoint) break;
        if (codePoint >= kHighSurrogateFirst && codePoint <= kHighSurrogateLast && j + 1 < units) {
            const u32 low = Gear::readU16(bytes.data() + position + (j + 1) * kUtf16UnitBytes);
            if (low >= kLowSurrogateFirst && low <= kLowSurrogateLast) {
                codePoint = kSupplementaryPlaneBase + ((codePoint - kHighSurrogateFirst) << kSurrogatePayloadBits) +
                            (low - kLowSurrogateFirst);
                ++j;
            }
        }

        if (codePoint < kUtf8OneByteLimit)
            out.push_back(char(codePoint));
        else if (codePoint < kUtf8TwoByteLimit) {
            out.push_back(char(kUtf8TwoByteLead | (codePoint >> 6)));
            out.push_back(char(kUtf8Continuation | (codePoint & kUtf8PayloadMask)));
        } else if (codePoint < kUtf8ThreeByteLimit) {
            out.push_back(char(kUtf8ThreeByteLead | (codePoint >> 12)));
            out.push_back(char(kUtf8Continuation | ((codePoint >> 6) & kUtf8PayloadMask)));
            out.push_back(char(kUtf8Continuation | (codePoint & kUtf8PayloadMask)));
        } else {
            out.push_back(char(kUtf8FourByteLead | (codePoint >> 18)));
            out.push_back(char(kUtf8Continuation | ((codePoint >> 12) & kUtf8PayloadMask)));
            out.push_back(char(kUtf8Continuation | ((codePoint >> 6) & kUtf8PayloadMask)));
            out.push_back(char(kUtf8Continuation | (codePoint & kUtf8PayloadMask)));
        }
    }

    return out;
}

// One node at `pos`; returns the position after it.
size_t parseNode(std::span<const u8> data, size_t pos, Node& out) {
    if (pos + kValueNodeHeaderSize > data.size()) throw Gear::LoadError("reflection: node past the end");
    out.hash = Gear::readU32(&data[pos]);
    out.type = data[pos + kNodeTypeOffset];
    out.flags = data[pos + kNodeFlagsOffset];
    out.attributes = Gear::readU16(&data[pos + kNodeAttributesOffset]);
    const u32 size = Gear::readU32(&data[pos + kNodeSizeOffset]);
    if (!(size & kContainerBit)) {  // a value
        if (pos + kValueNodeHeaderSize + size > data.size()) throw Gear::LoadError("reflection: value past the end");
        out.offset = pos + kValueNodeHeaderSize;
        out.value.assign(data.begin() + pos + kValueNodeHeaderSize, data.begin() + pos + kValueNodeHeaderSize + size);
        return pos + kValueNodeHeaderSize + size;
    }

    if (pos + kContainerHeaderSize > data.size()) throw Gear::LoadError("reflection: container past the end");
    const u32 count = Gear::readU32(&data[pos + kNodeCountOffset]);
    const size_t body = pos + kContainerHeaderSize, end = body + (size & kContainerSizeMask);
    if (end > data.size()) throw Gear::LoadError("reflection: container past the end");
    if (out.flags & kFlagArray) {  // an array: u32 ?, u32 capacity, u8 ?, u32 count, then the elements
        if (body + kArrayHeaderSize > end) throw Gear::LoadError("reflection: array header past the end");
        std::memcpy(out.arrayHeader.data(), data.data() + body, kArrayHeaderSize);
        const u32 packedCount = Gear::readU32(&data[body + kArrayCountOffset]);
        size_t position = body + kArrayHeaderSize;
        if (count > 0) {
            out.children.resize(count);
            for (Node& child : out.children) position = parseNode(data, position, child);
        } else if (packedCount > 0) {
            out.elementSize = (end - position) / packedCount;
            for (u32 i = 0; i < packedCount; i++) out.elements.push_back(position + i * out.elementSize);
            out.value.assign(data.begin() + position, data.begin() + end);
        }
    } else {
        out.children.resize(count);
        size_t position = body;
        for (Node& child : out.children) position = parseNode(data, position, child);
    }

    return end;
}

// A u32 as four little-endian bytes.
void append32(std::vector<u8>& out, u32 value) {
    for (u32 i = 0; i < 4; i++) out.push_back(u8(value >> (8 * i)));
}

void appendNode(std::vector<u8>& out, const Node& node) {
    const bool container = node.isStruct() || node.isArray() || !node.children.empty();
    std::vector<u8> body;
    if (node.isArray()) {
        body.insert(body.end(), node.arrayHeader.begin(), node.arrayHeader.end());
        const u32 count = node.children.empty() ? u32(node.elements.size()) : u32(node.children.size());
        for (u32 i = 0; i < 4; i++) body[kArrayCapacityOffset + i] = u8(count >> (8 * i));
        for (u32 i = 0; i < 4; i++) body[kArrayCountOffset + i] = u8(count >> (8 * i));
    }

    if (node.children.empty() && node.isArray()) body.insert(body.end(), node.value.begin(), node.value.end());
    for (const Node& child : node.children) appendNode(body, child);
    append32(out, node.hash);
    out.push_back(node.type);
    out.push_back(node.flags);
    out.push_back(u8(node.attributes));
    out.push_back(u8(node.attributes >> 8));
    append32(out, container ? kContainerBit | u32(body.size()) : u32(node.value.size()));
    if (container) {
        append32(out, u32(node.children.size()));
        out.insert(out.end(), body.begin(), body.end());
    } else {
        out.insert(out.end(), node.value.begin(), node.value.end());
    }
}

}  // namespace

std::vector<u8> encodeNode(const Node& node) {
    std::vector<u8> result;
    appendNode(result, node);
    return result;
}

Node decodeNode(const std::vector<u8>& bytes) {
    Node node;
    if (parseNode(bytes, 0, node) != bytes.size()) throw Gear::LoadError("reflection: trailing node bytes");
    return node;
}

File::File(const Resource& resource)
    : data_(resource.data, resource.data + resource.size), refs_(resource.refs, resource.refs + resource.refCount) {
    const std::span<const u8> data(data_);
    if (data.size() < kTreeHeaderSize || std::memcmp(data.data(), "KUHC", 4) != 0) {
        throw Gear::LoadError("reflection: no KUHC tree");
    }

    const u32 size = Gear::readU32(&data[kRootSizeOffset]);
    const u32 count = Gear::readU32(&data[kRootCountOffset]);
    const size_t end = kTreeHeaderSize + (size & kContainerSizeMask);

    if (end > data.size() || count == 0) throw Gear::LoadError("reflection: bad root");
    parseNode(data, kTreeHeaderSize, root_);  // the class node (further roots aren't used)
}

u32 File::keyAt(size_t dataOffset, u32 stored) const {
    for (const Reference& reference : refs_)
        if ((reference.flags & kReferenceKeyInData) && reference.role == dataOffset) return reference.key;
    return stored;
}

const Node* findField(const Node& node, u32 hash) {
    for (const Node& child : node.children)
        if (child.hash == hash && !child.isBaseClass()) return &child;
    for (const Node& child : node.children)
        if (child.isBaseClass())
            if (const Node* field = findField(child, hash)) return field;

    return nullptr;
}

namespace {
Node resolvedCopy(const Node& source, const File* file) {
    Node result = source;
    const bool key = source.type == kTypeSaveKey || source.type == kTypeObjectKey || source.type == kTypeCurveKey;
    if (file && key) {
        const size_t count = source.isArray() ? source.elements.size() : 1;
        for (size_t i = 0; i < count; ++i) {
            const size_t position = source.isArray() ? i * source.elementSize : 0;
            if (position + kWordBytes > result.value.size()) break;
            const size_t offset = source.isArray() ? source.elements[i] : source.offset;
            const u32 value = file->keyAt(offset, Gear::readU32(result.value.data() + position));
            for (u32 byteIndex = 0; byteIndex < 4; ++byteIndex) {
                result.value[position + byteIndex] = u8(value >> (8 * byteIndex));
            }
        }
    }

    for (size_t i = 0; i < source.children.size(); ++i) result.children[i] = resolvedCopy(source.children[i], file);
    return result;
}

void applyValues(Node& target, const Node& source) {
    // 0xBB2570 destroys every old vector element when its length changes. Equal-length
    // struct vectors read into their existing elements; scalar arrays replace their bytes.
    if (source.isArray()) {
        if (!source.children.empty() && source.children.size() == target.children.size()) {
            for (size_t i = 0; i < source.children.size(); ++i) applyValues(target.children[i], source.children[i]);
            target.arrayHeader = source.arrayHeader;
        } else {
            target = source;
        }

        return;
    }

    if (!source.isStruct() || !target.isStruct() || source.hash != target.hash) {
        target = source;
        return;
    }

    // 0xBB14C0: only fields present in the stream overwrite the constructed/default value.
    for (const Node& child : source.children) {
        const auto found = std::find_if(target.children.begin(), target.children.end(), [&](const Node& old) {
            return old.hash == child.hash && old.isBaseClass() == child.isBaseClass();
        });

        if (found == target.children.end())
            target.children.push_back(child);
        else
            applyValues(*found, child);
    }
}
}  // namespace

Node View::resolvedNode() const {
    Node result = defaultsNode_ ? resolvedCopy(*defaultsNode_, defaults_.get()) : Node{};
    if (instanceNode_) applyValues(result, resolvedCopy(*instanceNode_, instance_.get()));
    return result;
}

View::View(std::shared_ptr<const File> instance, const Node* instanceNode, std::shared_ptr<const File> defaults,
           const Node* defaultsNode)
    : instance_(std::move(instance)), defaults_(std::move(defaults)), instanceNode_(instanceNode),
      defaultsNode_(defaultsNode) {}

View::Found View::find(std::string_view name) const {
    const u32 nameHash = hashName(name);
    if (instanceNode_)
        if (const Node* node = findField(*instanceNode_, nameHash)) return {node, instance_.get()};
    if (defaultsNode_)
        if (const Node* node = findField(*defaultsNode_, nameHash)) return {node, defaults_.get()};

    return {};
}

std::optional<f32> View::f32Field(std::string_view name) const {
    const Found found = find(name);
    if (!found.node || found.node->value.size() != kWordBytes) return std::nullopt;
    return Gear::readF32(found.node->value.data());
}

std::optional<i32> View::i32Field(std::string_view name) const {
    const Found found = find(name);
    if (!found.node || found.node->value.size() != kWordBytes) return std::nullopt;
    return i32(Gear::readU32(found.node->value.data()));
}

std::optional<u32> View::u32Field(std::string_view name) const {
    const Found found = find(name);
    if (!found.node || found.node->value.empty()) return std::nullopt;
    if (found.node->value.size() == 1) return found.node->value[0];
    if (found.node->value.size() == 2) return Gear::readU16(found.node->value.data());

    return Gear::readU32(found.node->value.data());
}

std::optional<bool> View::boolField(std::string_view name) const {
    const Found found = find(name);
    if (!found.node || found.node->value.empty()) return std::nullopt;
    return found.node->value[0] != 0;
}

std::optional<std::string> View::stringField(std::string_view name) const {
    const Found found = find(name);
    return found.node ? stringValue(found.node->value, found.node->type, 0) : std::nullopt;
}

std::optional<Gear::Vec3> View::vec3Field(std::string_view name) const {
    const Found found = find(name);
    if (!found.node || found.node->value.size() < kVec3Bytes) return std::nullopt;
    const u8* bytes = found.node->value.data();
    return Gear::Vec3{Gear::readF32(bytes), Gear::readF32(bytes + 4), Gear::readF32(bytes + 8)};
}

bool View::f32x4Field(std::string_view name, f32 out[4]) const {
    const Found found = find(name);
    if (!found.node || found.node->value.size() < kVec4Bytes) return false;
    for (int i = 0; i < 4; i++) out[i] = Gear::readF32(found.node->value.data() + 4 * i);  // 4 bytes a float
    return true;
}

std::optional<Gear::Mat4> View::mat4Field(std::string_view name) const {
    const Found found = find(name);
    if (!found.node || found.node->value.size() < kMat4Bytes) return std::nullopt;
    Gear::Mat4 matrix;
    for (int i = 0; i < 16; i++) matrix.m[i] = Gear::readF32(found.node->value.data() + 4 * i);  // 16 floats

    return matrix;
}

std::optional<u32> View::keyField(std::string_view name) const {
    const Found found = find(name);
    if (!found.node || found.node->value.size() != kWordBytes) return std::nullopt;
    const u32 stored = Gear::readU32(found.node->value.data());
    return found.file ? found.file->keyAt(found.node->offset, stored) : stored;
}

View View::base(std::string_view className) const {
    const u32 classHash = hashName(className);
    auto direct = [classHash](const Node* node) {
        if (!node) return node;
        for (const Node& child : node->children)
            if (child.isBaseClass() && child.hash == classHash) return static_cast<const Node*>(&child);
        return node;
    };

    return keep(View(instance_, direct(instanceNode_), defaults_, direct(defaultsNode_)));
}

View View::structField(std::string_view name) const {
    // A struct field wraps the value's class node: m_Steering { rabbids::Steering { fields } }
    auto unwrap = [](const Node* node) {
        return node && node->children.size() == 1 && node->children[0].isStruct() ? &node->children[0] : node;
    };

    const u32 nameHash = hashName(name);
    const Node* instanceStruct = instanceNode_ ? unwrap(findField(*instanceNode_, nameHash)) : nullptr;
    const Node* defaultsStruct = defaultsNode_ ? unwrap(findField(*defaultsNode_, nameHash)) : nullptr;

    return keep(View(instance_, instanceStruct, defaults_, defaultsStruct));
}

size_t View::arraySize(std::string_view name) const {
    const Found found = find(name);
    if (!found.node) return 0;
    return found.node->children.empty() ? found.node->elements.size() : found.node->children.size();
}

View View::element(std::string_view name, size_t index) const {
    const u32 nameHash = hashName(name);
    const Node* instanceArray = instanceNode_ ? findField(*instanceNode_, nameHash) : nullptr;
    const Node* defaultsArray = defaultsNode_ ? findField(*defaultsNode_, nameHash) : nullptr;
    const Node* instanceElement =
        instanceArray && index < instanceArray->children.size() ? &instanceArray->children[index] : nullptr;
    const Node* defaultsElement =
        defaultsArray && index < defaultsArray->children.size() ? &defaultsArray->children[index] : nullptr;

    return keep(View(instance_, instanceElement, defaults_, defaultsElement));
}

std::optional<u32> View::keyElement(std::string_view name, size_t index) const {
    const Found found = find(name);
    if (!found.node || index >= found.node->elements.size() || found.node->elementSize != kWordBytes) {
        return std::nullopt;
    }

    const size_t elementOffset = found.node->elements[index];
    if (!found.file) {
        const size_t start = index * 4;  // 4 bytes a key
        if (start + kWordBytes > found.node->value.size()) return std::nullopt;
        return Gear::readU32(found.node->value.data() + start);
    }

    return found.file->keyAt(elementOffset, Gear::readU32(&found.file->data()[elementOffset]));
}

std::optional<u8> View::byteElement(std::string_view name, size_t index) const {
    const Found found = find(name);
    if (!found.node || found.node->elementSize != 1 || index >= found.node->elements.size()) return std::nullopt;
    return found.file ? found.file->data()[found.node->elements[index]] : found.node->value[index];
}

std::optional<std::string> View::stringElement(std::string_view name, size_t index) const {
    const Found found = find(name);
    if (!found.node || found.node->type != kTypeString16 || index >= found.node->elements.size()) return std::nullopt;

    // 0x34's packed array has no fixed element stride: each element is a u32
    // UTF-16 code-unit count followed by that many units (including the NUL).
    const std::vector<u8>& bytes = found.node->value;
    size_t position = 0;
    for (size_t i = 0; i <= index; ++i) {
        if (position + kWordBytes > bytes.size()) return std::nullopt;
        const u32 units = Gear::readU32(bytes.data() + position);
        if (units > (bytes.size() - position - kWordBytes) / kUtf16UnitBytes) return std::nullopt;
        if (i != index) {
            position += kWordBytes + size_t(units) * kUtf16UnitBytes;
            continue;
        }

        return stringValue(bytes, kTypeString16, position);
    }

    return std::nullopt;
}

std::optional<Gear::Vec3> View::vec3Element(std::string_view name, size_t index) const {
    const Found found = find(name);
    if (!found.node || index >= found.node->elements.size() || found.node->elementSize != kVec3Bytes) {
        return std::nullopt;
    }

    const u8* bytes = &found.file->data()[found.node->elements[index]];
    return Gear::Vec3{Gear::readF32(bytes), Gear::readF32(bytes + 4), Gear::readF32(bytes + 8)};
}

size_t View::bufferSize(std::string_view name) const {
    const Found found = find(name);
    if (!found.node || !found.node->isArray() || found.node->elementSize != 1) return 0;
    return found.node->elements.size();
}

View View::buffer(std::string_view name) const {
    const u32 nameHash = hashName(name);

    // The instance's field, else the defaults' (as find)
    const Node* field = instanceNode_ ? findField(*instanceNode_, nameHash) : nullptr;
    std::shared_ptr<const File> file = instance_;
    if (!field && defaultsNode_) {
        field = findField(*defaultsNode_, nameHash);
        file = defaults_;
    }

    if (!field || !field->isArray() || field->elementSize != 1 || field->elements.empty() || !file) return View();
    auto tree = std::make_shared<Node>();
    try {
        const std::span<const u8> data(file->data());
        const size_t end = parseNode(data, field->elements.front(), *tree);
        if (end > field->elements.front() + field->elements.size()) return View();
    } catch (const Gear::LoadError& e) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, kLogBufferParseFailed, "reflection: a buffer: %s", e.what());
        return View();
    }

    View view(file, tree.get(), nullptr, nullptr);
    view.owned_ = std::move(tree);
    return view;
}

Reflected::Reflected(const Resource& instance, const Resource* defaults) {
    instance_ = std::make_shared<const File>(instance);
    if (defaults) {
        try {
            defaults_ = std::make_shared<const File>(*defaults);
        } catch (const Gear::LoadError& e) {
            Gear::logCoded("Rabbids", Gear::Severity::Warning, kLogDefaultsParseFailed,
                           "reflection: the class defaults: %s", e.what());
        }
    }

    view_ = View(instance_, &instance_->root(), defaults_, defaults_ ? &defaults_->root() : nullptr);
}

}  // namespace reflx
