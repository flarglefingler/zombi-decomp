#pragma once

#include "Rabbids/Save/SaveManager/SaveManager.h"

// SaveRecordNodes (header): the helpers that build and read the save's reflected node trees (the profile, its
// worlds, the global and versus records), shared by the save manager's files (SaveManager.cpp,
// SaveManagerOptions.cpp, SaveManagerPlayer.cpp, SaveManagerRecords.cpp). A field is found or made by its name
// (hash), set from a typed value, and the arrays are written the way the shipped profiles have them. The record
// lookups (recordFind, recordForWrite) are the DLL's find-or-append over the worlds' lists.
// Was: save_record_nodes.h / save_record_nodes.cpp
// Specified by: docs/formats/reflection.md (the node format), docs/gameplay/loot.md, docs/gameplay/notebook.md.

namespace Rabbids::save_detail {

using reflx::Node;

// Node::type, the byte after the name hash (docs/formats/reflection.md, "Types") of the field types the save writes
namespace NodeType {
constexpr u8 kBool = 0x00;
constexpr u8 kU8 = 0x02;
constexpr u8 kI32 = 0x05;
constexpr u8 kU32 = 0x06;
constexpr u8 kF32 = 0x10;
constexpr u8 kStruct = 0x20;      // a class or a struct field
constexpr u8 kSaveKey = 0x27;     // the DLL's key type in the save stream (T276, docs/deviations.md)
constexpr u8 kVec3 = 0x30;        // three f32
constexpr u8 kString16 = 0x34;    // u32 unit count, then UTF-16LE units with the terminating zero
}  // namespace NodeType

// Node::flags (docs/formats/reflection.md, the node header)
namespace NodeFlag {
constexpr u8 kField = 0x04;       // the node is a field of its parent (a struct that is no field is a base class)
constexpr u8 kRootClass = 0x08;   // a root class (the profile, the ProfileInfo)
constexpr u8 kArray = 0x10;       // an array
constexpr u8 kArrayField = 0x14;  // kField | kArray: the flags the shipped profiles give an array field
}  // namespace NodeFlag

// The 13-byte header of an array node (Node::arrayHeader: u32 ?, u32 capacity, u8 ?, u32 count): the shipped
// arrays have their u8 at +8 set
namespace ArrayHeader {
constexpr size_t kMarkerIndex = 8;
constexpr u8 kShippedMarker = 1;
}  // namespace ArrayHeader

// The registered class names the save's records are made from, where one is used in several places (the game's own
// spelling: the name hash makes the node). The others stay literal at their one use.
namespace SaveClass {
constexpr const char* kEnumRef = "data::EnumRef";  // {m_value, m_enumKey}
constexpr const char* kPlayer = "rabbids_save::Player";
constexpr const char* kPlayerState = "rabbids_save::PlayerState";
constexpr const char* kPlayerDna = "rabbids_save::PlayerDna";
constexpr const char* kPlayerZombie = "rabbids_save::PlayerZombie";
constexpr const char* kAiModelRef = "rabbids_save::AIModelRef";  // {ownerKey}: the record's owner
constexpr const char* kQuestItem = "rabbids_save::QuestItem";
constexpr const char* kItem = "rabbids_save::Item";
constexpr const char* kInventoryContent = "rabbids_save::InventoryContent";
constexpr const char* kSpawnData = "rabbids::Entity_ChoosenSpawnData_Extended";
}  // namespace SaveClass

// 0x101BCC80 / 0x101C0E70: the first matching record, without creating a world or entry.
template <class Key, class Value>
const Value* recordFind(const std::vector<std::pair<Key, Value>>& records, Key key) {
    for (const auto& [owner, value] : records)
        if (owner == key) return &value;
    return nullptr;
}

// 0x101BCB90 / 0x101B73F0 / 0x101B7550: append on first write. Saves keep insertion order.
template <class Key, class Value>
Value& recordForWrite(std::vector<std::pair<Key, Value>>& records, Key key) {
    for (auto& [owner, value] : records)
        if (owner == key) return value;
    records.emplace_back(key, Value{});
    return records.back().second;
}

Node makeNode(const char* name, u8 type, u8 flags);
Node* find(Node& parent, const char* name);
Node& field(Node& parent, const char* name, u8 type, u8 flags = NodeFlag::kField);
Node& objectField(Node& parent, const char* name, const char* className);
Node& array(Node& parent, const char* name);
void put32(Node& node, u32 value);
void putF32(Node& node, f32 value);
void setI32(Node& parent, const char* name, i32 value);
void setU32(Node& parent, const char* name, u32 value);
void setKey(Node& parent, const char* name, u32 value);
void setF32(Node& parent, const char* name, f32 value);
void setBool(Node& parent, const char* name, bool value);
void setVec3(Node& parent, const char* name, Gear::Vec3 value);
reflx::View viewOf(const Node& node);
void bytesSet(Node& target, const std::vector<u8>& bytes);
void i32sSet(Node& target, const std::vector<i32>& values);
void u32sSet(Node& parent, const char* name, const std::vector<u32>& values);
void charactersSet(Node& profile, const std::vector<u8>& seen);
Node sequenceNode(u32 key, const SaveManager::SequencerRecord& record);
Node doorNode(u32 key, const SaveManager::DoorRecord& record);
Node flagNode(const char* className, u32 key, const char* name, bool value);
void rebirthTorchesFill(Node& state);
void note(const char* message);

}  // namespace Rabbids::save_detail
