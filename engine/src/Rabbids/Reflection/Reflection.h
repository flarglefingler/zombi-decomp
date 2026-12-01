#pragma once

#include <memory>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Abi/Reflection.h"
#include "Gear/Math/Math.h"
#include "Gear/Logging/Log.h"

// Reflection (header): the gamecode's reader of the reflected tuning data (docs/formats/reflection.md).
// Holds the reflx:: reader (File: a parsed .reflx / .rflxi; View: one struct's fields, the instance over the class
// defaults; Reflected: the pair of files) and Tuning, the class every gamecode class reads its reflected fields
// through (f / i / u / b / v / key by field name; a missing field is logged and read as 0). The reflx:: reader's
// code is Reflection.cpp, the separate zd_reflx library (it includes only what the gamecode may).
// Was: Reflection.h (the reflx:: reader), Tuning.h (Tuning)

// Reflection data: the gamecode's tuning values, as fields of reflected classes. A `.reflx`
// holds an instance's values, a `.rflxi` its class's defaults; the instance lists only what it
// changes. Format and name hash: docs/formats/reflection.md. This reader is the gamecode's
// (reflx::, linked into the gamecode library and the tools, never the engine): the engine hands
// the files over (Abi/Reflection.h).
namespace reflx {

// The field and class name hash (gamecode 0x1000B040).
u32 hashName(std::string_view name);

// A parsed .reflx or .rflxi.
class File {
public:
    explicit File(const Resource& resource);  // copies it; throws core::LoadError

    const Node& root() const { return root_; }  // the class node
    const std::vector<u8>& data() const { return data_; }

    // The key the reference table gives for the key stored at `dataOffset` (a reference with
    // flag 0x10000000 whose role is that offset), else `stored`: the resource container's rule
    // (res::Resource::keyAt, which the engine's loaders resolve through).
    u32 keyAt(size_t dataOffset, u32 stored) const;

private:
    std::vector<u8> data_;
    std::vector<Reference> refs_;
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
    std::optional<Gear::Vec3> vec3Field(std::string_view name) const;

    // Four floats (a 16-byte vector field), into out[0..3]; false when the field is missing
    bool f32x4Field(std::string_view name, f32 out[4]) const;

    // A 4×4 matrix (64 bytes: the X, Y, Z rows and the translation, as the game's transform block
    // and core::Mat4 keep them)
    std::optional<Gear::Mat4> mat4Field(std::string_view name) const;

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
    // the defaults' element with the same index [V 0xBB2570: the exe merges only when the instance's count equals the defaults' (the elements are read in place); with another count it default-constructs every element. The shipped data has no instance with another count: 80 of 80 arrays of structs agree, docs/formats/reflection.md]).
    size_t arraySize(std::string_view name) const;
    View element(std::string_view name, size_t index) const;

    // One packed element of a value array, as a key (keys) or raw u32.
    std::optional<u32> keyElement(std::string_view name, size_t index) const;
    std::optional<u8> byteElement(std::string_view name, size_t index) const;

    // The packed variable-length UTF-16 string arrays in Mng_Player.reflx.
    std::optional<std::string> stringElement(std::string_view name, size_t index) const;

    // One packed element of an array of vectors (12-byte elements).
    std::optional<Gear::Vec3> vec3Element(std::string_view name, size_t index) const;

    // A node tree held in a byte array field (an ai::Trigger's m_fileBuffer: the same format without
    // the KUHC header, docs/gameplay/flow/scripts.md 2): parsed from the bytes where they are in the
    // file (the instance's, else the defaults'), so its keys resolve through that file's references
    // at their offsets as any key does. An invalid view when the field is missing, empty or can't be
    // parsed.
    View buffer(std::string_view name) const;

    // A copy of the stored node, for the save manager's sparse reflected profile. The node may
    // contain only instance overrides; registered class defaults fill the other fields on load.
    const Node* rawNode() const { return instanceNode_ ? instanceNode_ : defaultsNode_; }

    // Copy the values after the class defaults and instance have both been read. Struct
    // fields retain defaults; a vector retains existing elements only when its count agrees
    // (0x61FCC0 -> 0x704790, 0xBB14C0, 0xBB2570). Resource keys are resolved in the copy.
    Node resolvedNode() const;

    // The byte size of a byte array field (0 without one)
    size_t bufferSize(std::string_view name) const;

private:
    struct Found {
        const Node* node = nullptr;
        const File* file = nullptr;
    };

    Found find(std::string_view name) const;

    // A view made from this one's nodes, holding its buffer's tree too
    View keep(View view) const {
        view.owned_ = owned_;
        return view;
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
    Reflected(const Resource& instance, const Resource* defaults);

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

namespace Rabbids {

// Reads the gamecode's reflected fields for the rabbids:: classes. Every tuning value comes from
// the data (the instance over its class defaults); a field that is missing from both is an error
// in our reading, logged, and read as 0.
class Tuning {
public:
    Tuning(const reflx::View& view, std::string_view what) : view_(view), what_(what) {}

    f32 readFloat(const char* name) const { return get(view_.f32Field(name), name, 0.0f); }
    i32 readInt(const char* name) const { return get(view_.i32Field(name), name, 0); }
    u32 readUint(const char* name) const { return get(view_.u32Field(name), name, 0u); }
    bool readBool(const char* name) const { return get(view_.boolField(name), name, false); }
    Gear::Vec3 readVec3(const char* name) const { return get(view_.vec3Field(name), name, Gear::Vec3{}); }

    // A curve or object key; 0 when the data says null.
    u32 readKey(const char* name) const { return get(view_.keyField(name), name, 0u); }

    const reflx::View& view() const { return view_; }

private:
    template <class T>
    T get(const std::optional<T>& value, const char* name, T fallback) const {
        if (value) return *value;

        // 9003: the log code of a field that is missing from the instance and from the defaults
        Gear::logCoded("Rabbids", Gear::Severity::Error, 9003, "%s: no field %s in the reflection data", what_.c_str(),
                       name);
        return fallback;
    }

    reflx::View view_;
    std::string what_;
};

}  // namespace Rabbids
