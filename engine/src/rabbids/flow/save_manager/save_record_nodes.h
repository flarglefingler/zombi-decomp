#pragma once

#include "rabbids/flow/save_manager/save_manager.h"

namespace rabbids::save_detail {

using reflx::Node;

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
Node& field(Node& parent, const char* name, u8 type, u8 flags = 4);
Node& objectField(Node& parent, const char* name, const char* className);
Node& array(Node& parent, const char* name);
void put32(Node& node, u32 value);
void putF32(Node& node, f32 value);
void setI32(Node& parent, const char* name, i32 value);
void setU32(Node& parent, const char* name, u32 value);
void setKey(Node& parent, const char* name, u32 value);
void setF32(Node& parent, const char* name, f32 value);
void setBool(Node& parent, const char* name, bool value);
void setVec3(Node& parent, const char* name, core::Vec3 v);
reflx::View viewOf(const Node& n);
void bytesSet(Node& a, const std::vector<u8>& bytes);
void i32sSet(Node& a, const std::vector<i32>& values);
void u32sSet(Node& parent, const char* name, const std::vector<u32>& values);
void charactersSet(Node& profile, const std::vector<u8>& seen);
Node sequenceNode(u32 key, const SaveManager::SequencerRecord& r);
Node doorNode(u32 key, const SaveManager::DoorRecord& r);
Node flagNode(const char* className, u32 key, const char* name, bool value);
void zd_RebirthTorchesFill(Node& state);
void note(const char* message);

}  // namespace rabbids::save_detail
