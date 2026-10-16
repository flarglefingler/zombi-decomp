#pragma once

#include <memory>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "abi/reflx.h"
#include "core/math.h"

// Reflection data: the gamecode's tuning values, as fields of reflected classes. A `.reflx`
// holds an instance's values, a `.rflxi` its class's defaults; the instance lists only what it
// changes. Format and name hash: docs/formats/reflection.md. This reader is the gamecode's
// (reflx::, linked into the gamecode library and the tools, never the engine): the engine hands
// the files over (abi/reflx.h).
namespace reflx {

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
    std::array<u8, 13> arrayHeader{};  // preserve the shipped array's writer header

    bool isStruct() const { return type == 0x20 && !(flags & 0x10); }
    bool isArray() const { return (flags & 0x10) != 0; }
    // A base class: a struct that isn't a field (the class's own node nests its bases first).
    bool isBaseClass() const { return isStruct() && !(flags & 0x04); }
};

// A parsed .reflx or .rflxi.
class File {
public:
    explicit File(const zd_Resource& resource);  // copies it; throws core::LoadError

    const Node& root() const { return root_; }  // the class node
    const std::vector<u8>& data() const { return data_; }
    // The key the reference table gives for the key stored at `dataOffset` (a reference with
    // flag 0x10000000 whose role is that offset), else `stored`: the resource container's rule
    // (res::Resource::keyAt, which the engine's loaders resolve through).
    u32 keyAt(size_t dataOffset, u32 stored) const;

private:
    std::vector<u8> data_;
    std::vector<zd_Reference> refs_;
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
    std::optional<std::string> stringField(std::string_view name) const;
    std::optional<core::Vec3> vec3Field(std::string_view name) const;
    // A 4×4 matrix (64 bytes: the X, Y, Z rows and the translation, as the game's transform block
    // and core::Mat4 keep them)
    std::optional<core::Mat4> mat4Field(std::string_view name) const;
    // A key (object or curve), through the file's reference table.
    std::optional<u32> keyField(std::string_view name) const;

    // A struct field (the node wraps the value's class node, which this unwraps).
    View structField(std::string_view name) const;
    // The base class of that name: the node's direct base-class child with the name's hash (in the
    // instance and in the defaults), or this node where there's none. [I] The engine's loader applies
    // a .reflx by the registered class's chain, so a stale base node (Zombie_Actor.reflx keeps an old
    // rabbids::Actor under rabbids::BunnyActor besides its rabbids::ActorDetector) is skipped: a class
    // reads its bases' fields through this.
    View base(std::string_view className) const;
    // An array's length, and one element of an array of structs (the instance's element over
    // the defaults' element with the same index [I: the merge isn't traced]).
    size_t arraySize(std::string_view name) const;
    View element(std::string_view name, size_t index) const;
    // One packed element of a value array, as a key (keys) or raw u32.
    std::optional<u32> keyElement(std::string_view name, size_t index) const;
    std::optional<u8> byteElement(std::string_view name, size_t index) const;
    // The packed variable-length UTF-16 string arrays in Mng_Player.reflx.
    std::optional<std::string> stringElement(std::string_view name, size_t index) const;
    // One packed element of an array of vectors (12-byte elements).
    std::optional<core::Vec3> vec3Element(std::string_view name, size_t index) const;
    // A node tree held in a byte array field (an ai::Trigger's m_fileBuffer: the same format without
    // the KUHC header, docs/gameplay/flow/scripts.md 2): parsed from the bytes where they are in the
    // file (the instance's, else the defaults'), so its keys resolve through that file's references
    // at their offsets as any key does. An invalid view when the field is missing, empty or can't be
    // parsed.
    View buffer(std::string_view name) const;
    // A copy of the stored node, for the save manager's sparse reflected profile. The node may
    // contain only instance overrides; registered class defaults fill the other fields on load.
    const Node* rawNode() const { return instanceNode_ ? instanceNode_ : defaultsNode_; }
    // The byte size of a byte array field (0 without one)
    size_t bufferSize(std::string_view name) const;

private:
    struct Found {
        const Node* node = nullptr;
        const File* file = nullptr;
    };
    Found find(std::string_view name) const;
    // A view made from this one's nodes, holding its buffer's tree too
    View keep(View v) const {
        v.owned_ = owned_;
        return v;
    }

    std::shared_ptr<const File> instance_, defaults_;
    const Node* instanceNode_ = nullptr;
    const Node* defaultsNode_ = nullptr;
    std::shared_ptr<const Node> owned_;  // a buffer's parsed tree, which instanceNode_ points into
};

// An instance (.reflx) over its class's defaults (.rflxi; null when the class has none).
class Reflected {
public:
    // Throws core::LoadError if the instance can't be parsed; defaults that can't be parsed only
    // log.
    Reflected(const zd_Resource& instance, const zd_Resource* defaults);

    const View& view() const { return view_; }

private:
    std::shared_ptr<const File> instance_, defaults_;
    View view_;
};

// The node with this hash among a struct's fields, searching base classes too; null if none.
const Node* findField(const Node& node, u32 hash);

// One reflection node without a KUHC header, as the engine's trigger buffers and the save
// reflection stream carry it. The save stream's outer framing is still [I] (flow/saves.md 4).
std::vector<u8> encodeNode(const Node& node);
Node decodeNode(const std::vector<u8>& bytes);

}  // namespace reflx
