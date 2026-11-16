#include "save_stream_check.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

#include "AiNative/ClassRegistrator.h"
#include "Gear/Core/Bytes.h"
#include "Reflection/IdentifiableServices.h"
#include "Reflection/NodeStream.h"

namespace Host::Tools {
namespace {
using reflx::Node;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Node& field(Node& node, u32 hash) {
    const auto found = std::find_if(node.children.begin(), node.children.end(),
                                    [hash](const Node& child) { return child.hash == hash; });
    if (found == node.children.end()) throw std::runtime_error("missing fixture field");
    return *found;
}

void set(Node& node, u32 value) {
    node.value.resize(4);
    for (u32 b = 0; b < 4; ++b) node.value[b] = u8(value >> (8 * b));
}

void array(Node& node, std::initializer_list<u32> values) {
    node.value.clear();
    node.elements.clear();
    for (u32 value : values) {
        node.elements.push_back(node.value.size());
        for (u32 b = 0; b < 4; ++b) node.value.push_back(u8(value >> (8 * b)));
    }
}
}  // namespace

int saveStreamCheck() {
    try {
        // Synthetic records isolate the EXE's compatibility rules without game data.
        // The descriptors are the same scalar/fixed/vector/string kinds as the saves.
        LyN::AiNative::ClassRegistrator classes;
        classes.recordRegister(
            {"element", 2, {{"number", 21, 0x00200406, 0, 0}}, [](Node& node) { set(field(node, 21), 0xFFFFFFFF); }});
        classes.recordRegister({"record",
                                1,
                                {
                                    {"scalar", 10, 0x00200406, 0, 0},
                                    {"fixed", 11, 0x00201006, 0, 3},
                                    {"vector", 12, 0x00201420, 2, 0},
                                    {"text", 13, 0x00200434, 0, 0},
                                },
                                nullptr});
        LyN::Reflection::IdentifiableServices service(classes);
        Node value = service.construct(1);
        set(field(value, 10), 42);
        array(field(value, 11), {1, 2, 3});
        field(value, 12).children.push_back(service.construct(2));
        set(field(field(value, 12).children[0], 21), 99);
        const auto bytes = service.write(value, 1, 1, 0xFF);
        require(Gear::readU32(bytes.data() + 4) == 0x420, "class descriptor");
        Node stream = LyN::Reflection::streamRead(bytes);
        require(stream.children.front().hash == 13 && stream.children.back().hash == 10,
                "reverse field registration order");
        require(field(stream, 13).value == std::vector<u8>({1, 0, 0, 0, 0, 0}),
                "empty UTF-16 string must include one terminator");

        Node restored = service.construct(1);
        service.read(bytes, restored, 0xFF);
        require(Gear::readU32(field(restored, 10).value.data()) == 42, "scalar round trip");
        require(Gear::readU32(field(field(restored, 12).children[0], 21).value.data()) == 99,
                "nested vector round trip");

        // 0xBB2200: fixed arrays preserve their suffix or skip surplus elements.
        Node partial = stream;
        partial.children = {field(stream, 11)};
        array(partial.children[0], {7});
        service.read(LyN::Reflection::streamWrite(partial), restored, 0xFF);
        require(field(restored, 11).value == std::vector<u8>({7, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0}),
                "short fixed array must retain its tail");
        array(partial.children[0], {8, 9, 10, 11});
        service.read(LyN::Reflection::streamWrite(partial), restored, 0xFF);
        require(field(restored, 11).value == std::vector<u8>({8, 0, 0, 0, 9, 0, 0, 0, 10, 0, 0, 0}),
                "long fixed array must ignore surplus values");
        require(Gear::readU32(field(restored, 10).value.data()) == 42, "absent field must survive");

        // 0xBB2570: equal vector length reads existing elements. A length change
        // reconstructs all elements, then reads the fields present in the stream.
        partial.children = {field(stream, 12)};
        partial.children[0].children[0].children.clear();
        service.read(LyN::Reflection::streamWrite(partial), restored, 0xFF);
        require(Gear::readU32(field(field(restored, 12).children[0], 21).value.data()) == 99,
                "same-sized vector must preserve absent members");
        partial.children[0].children.push_back(partial.children[0].children.front());
        service.read(LyN::Reflection::streamWrite(partial), restored, 0xFF);
        for (auto& element : field(restored, 12).children)
            require(Gear::readU32(field(element, 21).value.data()) == 0xFFFFFFFF,
                    "resized vector must run element constructors");

        auto truncated = bytes;
        truncated.pop_back();
        bool rejected = false;
        try {
            service.read(truncated, restored, 0xFF);
        } catch (const std::exception&) {
            rejected = true;
        }

        require(rejected, "truncated stream must be rejected");
        std::puts(
            "save stream: descriptors, order, UTF-16, fixed tails, vector constructors, absent fields, truncation pass");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "save stream: %s\n", error.what());
        return 1;
    }
}
}  // namespace Host::Tools
