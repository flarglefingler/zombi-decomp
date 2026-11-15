#include "reflx/identifiable_services.h"

#include <algorithm>

#include "ai/class_registrator.h"
#include "gear/bytes.h"
#include "gear/log.h"
#include "reflx/node_stream.h"

namespace reflx {
namespace {

const Node* field(const Node& value, u32 hash) {
    for (const Node& child : value.children)
        if (child.hash == hash && !child.isBaseClass()) return &child;
    return nullptr;
}

u32 scalarSize(u32 type) {
    switch (type) {
        case 0:
        case 1:
        case 2:
            return 1;
        case 3:
        case 4:
            return 2;
        case 5:
        case 6:
        case 0x10:
        case 0x27:
            return 4;
        case 0x30:
            return 12;
        case 0x35:
            return 16;
        default:
            throw core::LoadError(core::format("reflection: unregistered scalar type %X", type));
    }
}

void resizeArray(Node& node, size_t count, size_t stride) {
    node.elementSize = stride;
    node.value.resize(count * stride);
    node.elements.resize(count);
    for (size_t i = 0; i < count; ++i) node.elements[i] = i * stride;
    node.arrayHeader = {};
    node.arrayHeader[8] = 1;
}

bool included(u32 descriptor, u8 mask) {
    const u32 attributes = (descriptor >> 21) & 0xFF;
    return (attributes == 0 && (mask & 1)) || (attributes & mask);
}

std::vector<u8> stringBytes(const Node& value) {
    // 0x707FE0 / 0x707540: length includes the terminator, even for a null string.
    const size_t stride = value.type == 0x34 ? 2 : 1;
    size_t units = 0;
    if (value.value.size() >= 4) {
        const size_t available = (value.value.size() - 4) / stride;
        const size_t length = std::min<size_t>(core::readU32(value.value.data()), available);
        while (units < length) {
            const size_t p = 4 + units * stride;
            if (value.value[p] == 0 && (stride == 1 || value.value[p + 1] == 0)) break;
            ++units;
        }
    }

    std::vector<u8> result(4 + (units + 1) * stride, 0);
    for (u32 b = 0; b < 4; ++b) result[b] = u8((units + 1) >> (b * 8));
    if (units) std::copy_n(value.value.begin() + 4, units * stride, result.begin() + 4);
    return result;
}
}  // namespace

Node IdentifiableServices::zd_Construct(u32 classHash) const {
    const auto* record = classes_.record(classHash);
    if (!record) throw core::LoadError(core::format("reflection: unregistered record %08X", classHash));
    Node value;
    value.hash = classHash;
    value.type = 0x20;
    value.flags = 4;
    value.attributes = 0;

    // 0xBB2570: zero storage before invoking a newly allocated element's constructor.
    for (const auto& descriptor : record->fields) {
        Node child;
        child.hash = descriptor.hash;
        child.type = descriptor.type & 0xFF;
        child.flags = (descriptor.type >> 8) & 0xFF;
        child.attributes = descriptor.type >> 16;
        const u32 kind = (descriptor.type >> 10) & 0x3FF;
        if (kind == 4 || kind == 5) {
            if (child.type == 0x20) {
                for (u32 i = 0; i < descriptor.fixedCount; ++i)
                    child.children.push_back(zd_Construct(descriptor.classHash));
                child.arrayHeader[8] = 1;
            } else {
                resizeArray(child, kind == 4 ? descriptor.fixedCount : 0, scalarSize(child.type));
            }
        } else if (child.type == 0x20) {
            child.children.push_back(zd_Construct(descriptor.classHash));
        } else if (child.type == 0x33 || child.type == 0x34) {
            child.value = stringBytes(child);
        } else {
            child.value.resize(scalarSize(child.type), 0);
        }

        value.children.push_back(std::move(child));
    }

    if (record->construct) record->construct(value);
    return value;
}

Node IdentifiableServices::writeClass(const Node& value, u32 classHash, u32 kind, u8 mask) const {
    const auto* record = classes_.record(classHash);
    if (!record) throw core::LoadError(core::format("reflection: unregistered record %08X", classHash));
    Node output;
    output.hash = classHash;
    output.type = 0x20;
    output.flags = u8(kind << 2);
    output.attributes = 0;
    const Node constructed = zd_Construct(classHash);

    // 0xBB34A0 walks the descriptor list, which registration prepends to.
    for (auto it = record->fields.rbegin(); it != record->fields.rend(); ++it) {
        const auto& descriptor = *it;
        if (!included(descriptor.type, mask)) continue;
        const Node* source = field(value, descriptor.hash);
        if (!source) source = field(constructed, descriptor.hash);
        Node outputField = *source;
        outputField.type = descriptor.type & 0xFF;
        outputField.flags = (descriptor.type >> 8) & 0xFF;
        outputField.attributes = descriptor.type >> 16;
        outputField.children.clear();
        if (outputField.type == 0x20) {
            if (outputField.isArray()) {
                const size_t count = descriptor.fixedCount ? descriptor.fixedCount : source->children.size();
                for (size_t i = 0; i < count; ++i) {
                    const Node element =
                        i < source->children.size() ? source->children[i] : zd_Construct(descriptor.classHash);
                    outputField.children.push_back(writeClass(element, descriptor.classHash, 1, mask));
                }
            } else {
                const Node element =
                    source->children.empty() ? zd_Construct(descriptor.classHash) : source->children.front();
                outputField.children.push_back(writeClass(element, descriptor.classHash, 1, mask));
            }

            outputField.value.clear();
            outputField.elements.clear();
        } else if (outputField.isArray()) {
            const size_t count = descriptor.fixedCount ? descriptor.fixedCount : source->elements.size();
            resizeArray(outputField, count, scalarSize(outputField.type));
        } else if (outputField.type == 0x33 || outputField.type == 0x34) {
            outputField.value = stringBytes(outputField);
        } else if (outputField.value.size() != scalarSize(outputField.type)) {
            throw core::LoadError(core::format("reflection: invalid scalar size for %s.%s", record->name.c_str(),
                                               descriptor.name.c_str()));
        }

        output.children.push_back(std::move(outputField));
    }

    return output;
}

std::vector<u8> IdentifiableServices::zd_Write(const Node& value, u32 classHash, u32 kind, u8 mask) const {
    return zd_StreamWrite(writeClass(value, classHash, kind, mask));
}

void IdentifiableServices::readClass(const Node& source, Node& target, u8 mask) const {
    // 0xBB14C0 skips unknown classes and fields. Existing values survive absent fields.
    const auto* record = classes_.record(source.hash);
    if (!record || source.hash != target.hash) return;
    for (const Node& input : source.children) {
        const u32 descriptor = u32(input.type) | (u32(input.flags) << 8) | (u32(input.attributes) << 16);
        if (!included(descriptor, mask)) continue;
        const auto found = std::find_if(record->fields.begin(), record->fields.end(),
                                        [&](const auto& f) { return f.hash == input.hash; });
        if (found == record->fields.end()) continue;
        const auto& definition = *found;
        auto output = std::find_if(target.children.begin(), target.children.end(),
                                   [&](const Node& n) { return n.hash == input.hash; });

        if (output == target.children.end()) throw core::LoadError("reflection: unconstructed record");
        const u32 kind = (descriptor >> 10) & 0x3FF;
        if (kind != ((definition.type >> 10) & 0x3FF)) continue;
        const u32 type = definition.type & 0x3FF;
        if (input.type != type) {
            // 0xBB1FC0 only widens scalar integer types. It zero-extends the source.
            if (kind != 1 || type >= 7 || input.type > type || input.value.size() > 4) continue;
            u32 number = 0;
            for (size_t b = 0; b < input.value.size(); ++b) number |= u32(input.value[b]) << (b * 8);
            if (type == 0) number = number != 0;
            for (size_t b = 0; b < output->value.size(); ++b) output->value[b] = u8(number >> (b * 8));

            continue;
        }

        if (type == 0x20) {
            const size_t count = input.isArray() ? input.children.size() : 1;

            // 0xBB2200: a fixed array reads the shared prefix and skips surplus
            // stream elements. A shorter stream leaves the destination tail intact.
            const size_t destinationCount = definition.fixedCount ? definition.fixedCount : count;
            if (destinationCount != output->children.size()) {
                output->children.clear();
                for (size_t i = 0; i < destinationCount; ++i)
                    output->children.push_back(zd_Construct(definition.classHash));
            }

            for (size_t i = 0; i < std::min(input.children.size(), output->children.size()); ++i)
                readClass(input.children[i], output->children[i], mask);
        } else if (input.isArray()) {
            const size_t count = definition.fixedCount ? definition.fixedCount : input.elements.size();
            const size_t stride = scalarSize(type);
            if (input.value.size() != input.elements.size() * stride)
                throw core::LoadError("reflection: scalar array size mismatch");
            resizeArray(*output, count, stride);
            std::copy_n(input.value.begin(), std::min(count, input.elements.size()) * stride, output->value.begin());
        } else if (type == 0x33 || type == 0x34) {
            output->value = stringBytes(input);
        } else {
            if (input.value.size() != scalarSize(type)) throw core::LoadError("reflection: invalid scalar size");
            output->value = input.value;
        }
    }
}

void IdentifiableServices::zd_Read(const std::vector<u8>& stream, Node& value, u8 mask) const {
    const Node source = zd_StreamRead(stream);
    if (!value.hash) value = zd_Construct(source.hash);
    readClass(source, value, mask);
}

}  // namespace reflx
