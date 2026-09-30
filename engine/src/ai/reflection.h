#pragma once

#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "big/archive.h"
#include "core/math.h"
#include "res/resource.h"

// Reflection data: the gamecode's tuning values, as fields of reflected classes. A `.reflx`
// holds an instance's values, a `.rflxi` its class's defaults; the instance lists only what it
// changes. Format and name hash: docs/formats/reflection.md.
namespace ai {

// The field and class name hash (gamecode 0x1000B040).
u32 hashName(std::string_view name);

// One node of a file's KUHC tree.
struct Node {
    u32 hash = 0;
    u8 type = 0;   // 0x00 bool, 0x02 u8, 0x05 i32, 0x06 u32, 0x10 f32, 0x20 struct, 0x28 object key,
                   // 0x30 / 0x48 vec3, 0x31 curve key, 0x33 / 0x34 string, 0x35 vec4
    u8 flags = 0;  // 0x04 a field, 0x08 a root class, 0x10 an array
    size_t offset = 0;             // a value's byte offset in section 1 (keys resolve through the references)
    std::vector<u8> value;         // a value's bytes
    std::vector<Node> children;    // a struct's fields and base classes, or an array's struct elements
    std::vector<size_t> elements;  // an array's packed elements: their offsets in section 1
    size_t elementSize = 0;

    bool isStruct() const { return type == 0x20 && !(flags & 0x10); }
    bool isArray() const { return (flags & 0x10) != 0; }
    // A base class: a struct that isn't a field (the class's own node nests its bases first).
    bool isBaseClass() const { return isStruct() && !(flags & 0x04); }
};

// A parsed .reflx or .rflxi.
class File {
public:
    explicit File(res::Resource resource);  // throws core::LoadError

    const Node& root() const { return root_; }  // the class node
    const res::Resource& resource() const { return resource_; }

private:
    res::Resource resource_;
    Node root_;
};

// A view of one struct (a class, a struct field or an array element): the instance's node over
// the defaults' node, either of which may be missing. Fields are found by name in the node and
// its base classes; the instance's value wins.
class View {
public:
    View() = default;
    View(std::shared_ptr<const File> instance, const Node* instanceNode, std::shared_ptr<const File> defaults,
         const Node* defaultsNode);

    bool valid() const { return instanceNode_ || defaultsNode_; }

    std::optional<f32> f32Field(std::string_view name) const;
    std::optional<i32> i32Field(std::string_view name) const;
    std::optional<u32> u32Field(std::string_view name) const;
    std::optional<bool> boolField(std::string_view name) const;
    std::optional<core::Vec3> vec3Field(std::string_view name) const;
    // A key (object or curve), through the file's reference table.
    std::optional<u32> keyField(std::string_view name) const;

    // A struct field (the node wraps the value's class node, which this unwraps).
    View structField(std::string_view name) const;
    // An array's length, and one element of an array of structs (the instance's element over
    // the defaults' element with the same index [I: the merge isn't traced]).
    size_t arraySize(std::string_view name) const;
    View element(std::string_view name, size_t index) const;
    // One packed element of a value array, as a key (keys) or raw u32.
    std::optional<u32> keyElement(std::string_view name, size_t index) const;

private:
    struct Found {
        const Node* node = nullptr;
        const File* file = nullptr;
    };
    Found find(std::string_view name) const;

    std::shared_ptr<const File> instance_, defaults_;
    const Node* instanceNode_ = nullptr;
    const Node* defaultsNode_ = nullptr;
};

// An instance (.reflx) with its class's defaults (the .rflxi named after the root class, e.g.
// rabbids::PlayableActor -> rabbids_PlayableActor.rflxi).
class Reflected {
public:
    // className: the instance's class ("rabbids::PlayableActor"), which names its defaults file.
    // Throws core::LoadError if the instance can't be read; a missing defaults file only logs.
    Reflected(const big::Library& library, u32 instanceKey, std::string_view className);

    const View& view() const { return view_; }

private:
    std::shared_ptr<const File> instance_, defaults_;
    View view_;
};

// The node with this hash among a struct's fields, searching base classes too; null if none.
const Node* findField(const Node& node, u32 hash);

}  // namespace ai
