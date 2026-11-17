// SaveRecordNodes (source): the helpers that build and read the save's reflected node trees (SaveRecordNodes.h):
// make a node by the class or field name, find or add a field, set a typed value, write an array the way the shipped
// profiles have it (the packed u8, i32 and u32 arrays, the characters' vector), and the node of one world record
// (a sequencer, a door, a flag record). It also holds the rebirth's torch refill (0x101BDDF0) and the flow log note.
// Was: save_record_nodes.cpp
// Specified by: docs/formats/reflection.md (the node format).

#include "Rabbids/Save/SaveManager/SaveRecordNodes.h"

#include <cstdio>
#include <cstring>

#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Library/Library.h"

namespace Rabbids::save_detail {

namespace {

// Sizes of the packed values (bytes, bits)
constexpr u32 kWordBytes = 4;  // an i32, a u32, an f32 or a key
constexpr u32 kBitsPerByte = 8;
constexpr u32 kVec3Bytes = 12;  // three f32

// The inventory's torch items (0x101BDDF0): 0x1F7 on, 0x1F6 off
constexpr i32 kItemTorchOff = 0x1F6;
constexpr i32 kItemTorchOn = 0x1F7;
constexpr i32 kTorchFullCharge = 99;  // the rebirth's count and countMax of a new survivor's torch
}  // namespace

Node makeNode(const char* name, u8 type, u8 flags) {
    if (type == NodeType::kStruct && std::strstr(name, "::"))
        return g_reflx_IdentifiableServicesInterface->construct(reflx::hashName(name));

    Node node;
    node.hash = reflx::hashName(name);
    node.type = type;
    node.flags = flags;

    return node;
}

Node* find(Node& parent, const char* name) {
    const u32 hash = reflx::hashName(name);
    for (Node& child : parent.children)
        if (child.hash == hash && !child.isBaseClass()) return &child;
    for (Node& child : parent.children)
        if (child.isBaseClass())
            if (Node* found = find(child, name)) return found;

    return nullptr;
}

Node& field(Node& parent, const char* name, u8 type, u8 flags) {
    if (Node* existing = find(parent, name)) return *existing;
    parent.children.push_back(makeNode(name, type, flags));
    return parent.children.back();
}

Node& objectField(Node& parent, const char* name, const char* className) {
    Node& objectNode = field(parent, name, NodeType::kStruct);
    if (objectNode.children.empty()) objectNode.children.push_back(makeNode(className, NodeType::kStruct, 0));
    return objectNode.children.front();
}

void put32(Node& node, u32 value) {
    node.value.resize(kWordBytes);
    for (u32 i = 0; i < kWordBytes; i++) node.value[i] = u8(value >> (kBitsPerByte * i));
}

void putF32(Node& node, f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, sizeof(bits));
    put32(node, bits);
}

void setI32(Node& parent, const char* name, i32 value) { put32(field(parent, name, NodeType::kI32), u32(value)); }
void setU32(Node& parent, const char* name, u32 value) { put32(field(parent, name, NodeType::kU32), value); }
void setKey(Node& parent, const char* name, u32 value) { put32(field(parent, name, NodeType::kSaveKey), value); }
void setF32(Node& parent, const char* name, f32 value) { putF32(field(parent, name, NodeType::kF32), value); }
void setBool(Node& parent, const char* name, bool value) { field(parent, name, NodeType::kBool).value = {u8(value)}; }

void setVec3(Node& parent, const char* name, Gear::Vec3 value) {
    Node& node = field(parent, name, NodeType::kVec3);
    node.value.resize(kVec3Bytes);
    const f32 components[] = {value.x, value.y, value.z};
    std::memcpy(node.value.data(), components, sizeof(components));
}

Node& array(Node& parent, const char* name) {
    Node& arrayNode = field(parent, name, NodeType::kStruct, NodeFlag::kArrayField);
    arrayNode.flags |= NodeFlag::kArray;

    // shipped reflection arrays' 13-byte header
    arrayNode.arrayHeader[ArrayHeader::kMarkerIndex] = ArrayHeader::kShippedMarker;
    arrayNode.children.clear();
    arrayNode.elements.clear();
    arrayNode.value.clear();

    return arrayNode;
}

reflx::View viewOf(const Node& node) { return reflx::View({}, &node, {}, nullptr); }

// An array of u8 elements, readable back through the in-memory profile (View::byteElement reads an
// unparsed node's bytes only with an element size of 1)
void bytesSet(Node& target, const std::vector<u8>& bytes) {
    target.elementSize = 1;
    target.elements.resize(bytes.size());
    for (size_t i = 0; i < bytes.size(); ++i) target.elements[i] = i;
    target.value = bytes;
}

// An array of i32 elements (type 5), read back as View::keyElement's raw u32 (no reference at their
// offsets)
void i32sSet(Node& target, const std::vector<i32>& values) {
    target.elementSize = kWordBytes;
    target.elements.resize(values.size());
    target.value.resize(values.size() * kWordBytes);
    for (size_t i = 0; i < values.size(); ++i) {
        target.elements[i] = i * kWordBytes;
        for (u32 b = 0; b < kWordBytes; b++)
            target.value[i * kWordBytes + b] = u8(u32(values[i]) >> (kBitsPerByte * b));
    }
}

// An array of u32 (type 6) elements as the shipped profiles have them (flags 0x14, the header's
// byte 8 at 1)
void u32sSet(Node& parent, const char* name, const std::vector<u32>& values) {
    Node& arrayNode = field(parent, name, NodeType::kU32, NodeFlag::kArrayField);
    arrayNode.flags |= NodeFlag::kArray;
    arrayNode.arrayHeader[ArrayHeader::kMarkerIndex] = ArrayHeader::kShippedMarker;
    arrayNode.children.clear();
    std::vector<i32> asI32s(values.begin(), values.end());
    i32sSet(arrayNode, asI32s);
}

// 0x101C6FB0 registers PlayerManagerSave.characters as a vector of CharacterSave,
// not a packed byte array. CharacterSave's sole field is seen (0x101C6740).
void charactersSet(Node& profile, const std::vector<u8>& seen) {
    Node& manager = objectField(profile, "playerManager", "rabbids_save::PlayerManagerSave");
    Node& characters = array(manager, "characters");
    characters.type = NodeType::kStruct;
    for (u8 value : seen) {
        Node character = makeNode("rabbids_save::CharacterSave", NodeType::kStruct, NodeFlag::kField);
        setBool(character, "seen", value != 0);
        characters.children.push_back(std::move(character));
    }
}

Node sequenceNode(u32 key, const SaveManager::SequencerRecord& record) {
    Node node = makeNode("rabbids_save::SequencerLD", NodeType::kStruct, NodeFlag::kField);
    setKey(objectField(node, "aiRef", SaveClass::kAiModelRef), "ownerKey", key);
    setBool(node, "complete", record.complete);
    bytesSet(field(node, "details", NodeType::kU8, NodeFlag::kArrayField), record.details);

    return node;
}

Node doorNode(u32 key, const SaveManager::DoorRecord& record) {
    Node node = makeNode("rabbids_save::Door", NodeType::kStruct, NodeFlag::kField);
    setKey(objectField(node, "aiRef", SaveClass::kAiModelRef), "ownerKey", key);
    field(node, "state", NodeType::kU8).value = {u8(record.state)};
    setU32(node, "unlockedBlockers", record.unlockedBlockers);
    setI32(node, "code", record.digicodeUnlockNumber);

    return node;
}

Node flagNode(const char* className, u32 key, const char* name, bool value) {
    Node node = makeNode(className, NodeType::kStruct, NodeFlag::kField);
    setKey(objectField(node, "aiRef", SaveClass::kAiModelRef), "ownerKey", key);
    setBool(node, name, value);
    return node;
}

// 0x101BDDF0 (on the save manager, after 0x101BB790's 0x101BAFB0): every item of the player
// state's inventory layout (+0xB9C, count +0xBA0, 0xC bytes {type, count, countMax}) that is a
// torch, 0x1F7 (on) or 0x1F6 (off), gets count and countMax 99: a new survivor's torch is full
void rebirthTorchesFill(Node& state) {
    Node* items = find(objectField(state, "inventoryLayout", "rabbids_save::InventoryLayout"), "items");
    if (!items) return;

    for (Node& item : items->children) {
        const i32 type = viewOf(item).i32Field("type").value_or(-1);
        if (type != kItemTorchOn && type != kItemTorchOff) continue;
        setI32(item, "countMax", kTorchFullCharge);
        setI32(item, "count", kTorchFullCharge);
    }
}

void note(const char* message) {
    FlowEvent event{FlowEvent::kNote};
    std::snprintf(event.text, sizeof(event.text), "%s", message);
    flowLogAdd(event);
}
}  // namespace Rabbids::save_detail
