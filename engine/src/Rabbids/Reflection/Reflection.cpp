#include "Rabbids/Reflection/Reflection.h"

#include <algorithm>
#include <cstring>
#include <span>
#include <string>

#include "Gear/Core/Bytes.h"
#include "Gear/Logging/Log.h"

namespace reflx {

u32 hashName(std::string_view name) {
    u32 h = 0;
    for (char c : name) {
        const u64 v = (u64(h) * 61) ^ u64(i64(static_cast<signed char>(c)) - 32);
        h = u32(v >> 32) ^ u32(v);
    }

    return h;
}

namespace {

std::optional<std::string> stringValue(const std::vector<u8>& bytes, u8 type, size_t p) {
    if (p + 4 > bytes.size() || (type != 0x33 && type != 0x34)) return std::nullopt;
    const u32 units = Gear::readU32(bytes.data() + p);
    p += 4;
    const size_t stride = type == 0x34 ? 2 : 1;
    if (units > (bytes.size() - p) / stride) return std::nullopt;
    std::string out;
    for (u32 j = 0; j < units; ++j) {
        if (type == 0x33) {
            if (!bytes[p + j]) break;
            out.push_back(char(bytes[p + j]));
            continue;
        }

        u32 cp = Gear::readU16(bytes.data() + p + j * 2);
        if (!cp) break;
        if (cp >= 0xD800 && cp <= 0xDBFF && j + 1 < units) {
            const u32 low = Gear::readU16(bytes.data() + p + (j + 1) * 2);
            if (low >= 0xDC00 && low <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                ++j;
            }
        }

        if (cp < 0x80)
            out.push_back(char(cp));
        else if (cp < 0x800) {
            out.push_back(char(0xC0 | (cp >> 6)));
            out.push_back(char(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(char(0xE0 | (cp >> 12)));
            out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(char(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(char(0xF0 | (cp >> 18)));
            out.push_back(char(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(char(0x80 | (cp & 0x3F)));
        }
    }

    return out;
}

// One node at `pos`; returns the position after it.
size_t parseNode(std::span<const u8> data, size_t pos, Node& out) {
    if (pos + 12 > data.size()) throw Gear::LoadError("reflection: node past the end");
    out.hash = Gear::readU32(&data[pos]);
    out.type = data[pos + 4];
    out.flags = data[pos + 5];
    out.attributes = Gear::readU16(&data[pos + 6]);
    const u32 size = Gear::readU32(&data[pos + 8]);
    if (!(size & 0x80000000u)) {  // a value
        if (pos + 12 + size > data.size()) throw Gear::LoadError("reflection: value past the end");
        out.offset = pos + 12;
        out.value.assign(data.begin() + pos + 12, data.begin() + pos + 12 + size);
        return pos + 12 + size;
    }

    if (pos + 16 > data.size()) throw Gear::LoadError("reflection: container past the end");
    const u32 count = Gear::readU32(&data[pos + 12]);
    const size_t body = pos + 16, end = body + (size & 0x7FFFFFFFu);
    if (end > data.size()) throw Gear::LoadError("reflection: container past the end");
    if (out.flags & 0x10) {  // an array: u32 ?, u32 capacity, u8 ?, u32 count, then the elements
        if (body + 13 > end) throw Gear::LoadError("reflection: array header past the end");
        std::memcpy(out.arrayHeader.data(), data.data() + body, 13);
        const u32 n = Gear::readU32(&data[body + 9]);
        size_t p = body + 13;
        if (count > 0) {
            out.children.resize(count);
            for (Node& c : out.children) p = parseNode(data, p, c);
        } else if (n > 0) {
            out.elementSize = (end - p) / n;
            for (u32 i = 0; i < n; i++) out.elements.push_back(p + i * out.elementSize);
            out.value.assign(data.begin() + p, data.begin() + end);
        }
    } else {
        out.children.resize(count);
        size_t p = body;
        for (Node& c : out.children) p = parseNode(data, p, c);
    }

    return end;
}

void append32(std::vector<u8>& out, u32 value) {
    for (u32 i = 0; i < 4; i++) out.push_back(u8(value >> (8 * i)));
}

void appendNode(std::vector<u8>& out, const Node& node) {
    const bool container = node.isStruct() || node.isArray() || !node.children.empty();
    std::vector<u8> body;
    if (node.isArray()) {
        body.insert(body.end(), node.arrayHeader.begin(), node.arrayHeader.end());
        const u32 count = node.children.empty() ? u32(node.elements.size()) : u32(node.children.size());
        for (u32 i = 0; i < 4; i++) body[4 + i] = u8(count >> (8 * i));
        for (u32 i = 0; i < 4; i++) body[9 + i] = u8(count >> (8 * i));
    }

    if (node.children.empty() && node.isArray()) body.insert(body.end(), node.value.begin(), node.value.end());
    for (const Node& child : node.children) appendNode(body, child);
    append32(out, node.hash);
    out.push_back(node.type);
    out.push_back(node.flags);
    out.push_back(u8(node.attributes));
    out.push_back(u8(node.attributes >> 8));
    append32(out, container ? 0x80000000u | u32(body.size()) : u32(node.value.size()));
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
    if (data.size() < 16 || std::memcmp(data.data(), "KUHC", 4) != 0) throw Gear::LoadError("reflection: no KUHC tree");
    const u32 size = Gear::readU32(&data[8]);
    const u32 count = Gear::readU32(&data[12]);
    const size_t end = 16 + (size & 0x7FFFFFFFu);

    if (end > data.size() || count == 0) throw Gear::LoadError("reflection: bad root");
    parseNode(data, 16, root_);  // the class node (further roots aren't used)
}

u32 File::keyAt(size_t dataOffset, u32 stored) const {
    for (const Reference& r : refs_)
        if ((r.flags & 0x10000000u) && r.role == dataOffset) return r.key;
    return stored;
}

const Node* findField(const Node& node, u32 hash) {
    for (const Node& c : node.children)
        if (c.hash == hash && !c.isBaseClass()) return &c;
    for (const Node& c : node.children)
        if (c.isBaseClass())
            if (const Node* f = findField(c, hash)) return f;

    return nullptr;
}

namespace {
Node resolvedCopy(const Node& source, const File* file) {
    Node result = source;
    const bool key = source.type == 0x27 || source.type == 0x28 || source.type == 0x31;
    if (file && key) {
        const size_t count = source.isArray() ? source.elements.size() : 1;
        for (size_t i = 0; i < count; ++i) {
            const size_t p = source.isArray() ? i * source.elementSize : 0;
            if (p + 4 > result.value.size()) break;
            const size_t offset = source.isArray() ? source.elements[i] : source.offset;
            const u32 value = file->keyAt(offset, Gear::readU32(result.value.data() + p));
            for (u32 b = 0; b < 4; ++b) result.value[p + b] = u8(value >> (8 * b));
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
    const u32 h = hashName(name);
    if (instanceNode_)
        if (const Node* n = findField(*instanceNode_, h)) return {n, instance_.get()};
    if (defaultsNode_)
        if (const Node* n = findField(*defaultsNode_, h)) return {n, defaults_.get()};

    return {};
}

std::optional<f32> View::f32Field(std::string_view name) const {
    const Found f = find(name);
    if (!f.node || f.node->value.size() != 4) return std::nullopt;
    return Gear::readF32(f.node->value.data());
}

std::optional<i32> View::i32Field(std::string_view name) const {
    const Found f = find(name);
    if (!f.node || f.node->value.size() != 4) return std::nullopt;
    return i32(Gear::readU32(f.node->value.data()));
}

std::optional<u32> View::u32Field(std::string_view name) const {
    const Found f = find(name);
    if (!f.node || f.node->value.empty()) return std::nullopt;
    if (f.node->value.size() == 1) return f.node->value[0];
    if (f.node->value.size() == 2) return Gear::readU16(f.node->value.data());

    return Gear::readU32(f.node->value.data());
}

std::optional<bool> View::boolField(std::string_view name) const {
    const Found f = find(name);
    if (!f.node || f.node->value.empty()) return std::nullopt;
    return f.node->value[0] != 0;
}

std::optional<std::string> View::stringField(std::string_view name) const {
    const Found f = find(name);
    return f.node ? stringValue(f.node->value, f.node->type, 0) : std::nullopt;
}

std::optional<Gear::Vec3> View::vec3Field(std::string_view name) const {
    const Found f = find(name);
    if (!f.node || f.node->value.size() < 12) return std::nullopt;
    const u8* p = f.node->value.data();
    return Gear::Vec3{Gear::readF32(p), Gear::readF32(p + 4), Gear::readF32(p + 8)};
}

bool View::f32x4Field(std::string_view name, f32 out[4]) const {
    const Found f = find(name);
    if (!f.node || f.node->value.size() < 16) return false;
    for (int i = 0; i < 4; i++) out[i] = Gear::readF32(f.node->value.data() + 4 * i);
    return true;
}

std::optional<Gear::Mat4> View::mat4Field(std::string_view name) const {
    const Found f = find(name);
    if (!f.node || f.node->value.size() < 64) return std::nullopt;
    Gear::Mat4 m;
    for (int i = 0; i < 16; i++) m.m[i] = Gear::readF32(f.node->value.data() + 4 * i);

    return m;
}

std::optional<u32> View::keyField(std::string_view name) const {
    const Found f = find(name);
    if (!f.node || f.node->value.size() != 4) return std::nullopt;
    const u32 stored = Gear::readU32(f.node->value.data());
    return f.file ? f.file->keyAt(f.node->offset, stored) : stored;
}

View View::base(std::string_view className) const {
    const u32 h = hashName(className);
    auto direct = [h](const Node* n) {
        if (!n) return n;
        for (const Node& c : n->children)
            if (c.isBaseClass() && c.hash == h) return static_cast<const Node*>(&c);
        return n;
    };

    return keep(View(instance_, direct(instanceNode_), defaults_, direct(defaultsNode_)));
}

View View::structField(std::string_view name) const {
    // A struct field wraps the value's class node: m_Steering { rabbids::Steering { fields } }
    auto unwrap = [](const Node* n) {
        return n && n->children.size() == 1 && n->children[0].isStruct() ? &n->children[0] : n;
    };

    const u32 h = hashName(name);
    const Node* i = instanceNode_ ? unwrap(findField(*instanceNode_, h)) : nullptr;
    const Node* d = defaultsNode_ ? unwrap(findField(*defaultsNode_, h)) : nullptr;

    return keep(View(instance_, i, defaults_, d));
}

size_t View::arraySize(std::string_view name) const {
    const Found f = find(name);
    if (!f.node) return 0;
    return f.node->children.empty() ? f.node->elements.size() : f.node->children.size();
}

View View::element(std::string_view name, size_t index) const {
    const u32 h = hashName(name);
    const Node* i = instanceNode_ ? findField(*instanceNode_, h) : nullptr;
    const Node* d = defaultsNode_ ? findField(*defaultsNode_, h) : nullptr;
    const Node* ie = i && index < i->children.size() ? &i->children[index] : nullptr;
    const Node* de = d && index < d->children.size() ? &d->children[index] : nullptr;

    return keep(View(instance_, ie, defaults_, de));
}

std::optional<u32> View::keyElement(std::string_view name, size_t index) const {
    const Found f = find(name);
    if (!f.node || index >= f.node->elements.size() || f.node->elementSize != 4) return std::nullopt;
    const size_t off = f.node->elements[index];
    if (!f.file) {
        const size_t start = index * 4;
        if (start + 4 > f.node->value.size()) return std::nullopt;
        return Gear::readU32(f.node->value.data() + start);
    }

    return f.file->keyAt(off, Gear::readU32(&f.file->data()[off]));
}

std::optional<u8> View::byteElement(std::string_view name, size_t index) const {
    const Found f = find(name);
    if (!f.node || f.node->elementSize != 1 || index >= f.node->elements.size()) return std::nullopt;
    return f.file ? f.file->data()[f.node->elements[index]] : f.node->value[index];
}

std::optional<std::string> View::stringElement(std::string_view name, size_t index) const {
    const Found f = find(name);
    if (!f.node || f.node->type != 0x34 || index >= f.node->elements.size()) return std::nullopt;

    // 0x34's packed array has no fixed element stride: each element is a u32
    // UTF-16 code-unit count followed by that many units (including the NUL).
    const std::vector<u8>& bytes = f.node->value;
    size_t p = 0;
    for (size_t i = 0; i <= index; ++i) {
        if (p + 4 > bytes.size()) return std::nullopt;
        const u32 units = Gear::readU32(bytes.data() + p);
        if (units > (bytes.size() - p - 4) / 2) return std::nullopt;
        if (i != index) {
            p += 4 + size_t(units) * 2;
            continue;
        }

        return stringValue(bytes, 0x34, p);
    }

    return std::nullopt;
}

std::optional<Gear::Vec3> View::vec3Element(std::string_view name, size_t index) const {
    const Found f = find(name);
    if (!f.node || index >= f.node->elements.size() || f.node->elementSize != 12) return std::nullopt;
    const u8* p = &f.file->data()[f.node->elements[index]];
    return Gear::Vec3{Gear::readF32(p), Gear::readF32(p + 4), Gear::readF32(p + 8)};
}

size_t View::bufferSize(std::string_view name) const {
    const Found f = find(name);
    if (!f.node || !f.node->isArray() || f.node->elementSize != 1) return 0;
    return f.node->elements.size();
}

View View::buffer(std::string_view name) const {
    const u32 h = hashName(name);

    // The instance's field, else the defaults' (as find)
    const Node* n = instanceNode_ ? findField(*instanceNode_, h) : nullptr;
    std::shared_ptr<const File> file = instance_;
    if (!n && defaultsNode_) {
        n = findField(*defaultsNode_, h);
        file = defaults_;
    }

    if (!n || !n->isArray() || n->elementSize != 1 || n->elements.empty() || !file) return View();
    auto node = std::make_shared<Node>();
    try {
        const std::span<const u8> data(file->data());
        const size_t end = parseNode(data, n->elements.front(), *node);
        if (end > n->elements.front() + n->elements.size()) return View();
    } catch (const Gear::LoadError& e) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9002, "reflection: a buffer: %s", e.what());
        return View();
    }

    View v(file, node.get(), nullptr, nullptr);
    v.owned_ = std::move(node);
    return v;
}

Reflected::Reflected(const Resource& instance, const Resource* defaults) {
    instance_ = std::make_shared<const File>(instance);
    if (defaults) {
        try {
            defaults_ = std::make_shared<const File>(*defaults);
        } catch (const Gear::LoadError& e) {
            Gear::logCoded("Rabbids", Gear::Severity::Warning, 9010, "reflection: the class defaults: %s", e.what());
        }
    }

    view_ = View(instance_, &instance_->root(), defaults_, defaults_ ? &defaults_->root() : nullptr);
}

}  // namespace reflx
