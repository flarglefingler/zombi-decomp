#include "rabbids/flow/save_manager/save_record_nodes.h"

#include <cstdio>
#include <cstring>

#include "rabbids/flow/flow_log.h"
#include "rabbids/interfaces.h"

namespace rabbids::save_detail {

Node makeNode(const char* name, u8 type, u8 flags) {
    if (type == 0x20 && std::strstr(name, "::"))
        return g_reflx_IdentifiableServicesInterface->zd_Construct(reflx::hashName(name));

    Node n;
    n.hash = reflx::hashName(name);
    n.type = type;
    n.flags = flags;

    return n;
}

Node* find(Node& parent, const char* name) {
    const u32 hash = reflx::hashName(name);
    for (Node& n : parent.children)
        if (n.hash == hash && !n.isBaseClass()) return &n;
    for (Node& n : parent.children)
        if (n.isBaseClass())
            if (Node* f = find(n, name)) return f;

    return nullptr;
}

Node& field(Node& parent, const char* name, u8 type, u8 flags) {
    if (Node* n = find(parent, name)) return *n;
    parent.children.push_back(makeNode(name, type, flags));
    return parent.children.back();
}

Node& objectField(Node& parent, const char* name, const char* className) {
    Node& f = field(parent, name, 0x20);
    if (f.children.empty()) f.children.push_back(makeNode(className, 0x20, 0));
    return f.children.front();
}

void put32(Node& node, u32 value) {
    node.value.resize(4);
    for (u32 i = 0; i < 4; i++) node.value[i] = u8(value >> (8 * i));
}

void putF32(Node& node, f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, sizeof(bits));
    put32(node, bits);
}

void setI32(Node& parent, const char* name, i32 value) { put32(field(parent, name, 5), u32(value)); }
void setU32(Node& parent, const char* name, u32 value) { put32(field(parent, name, 6), value); }
void setKey(Node& parent, const char* name, u32 value) { put32(field(parent, name, 0x27), value); }
void setF32(Node& parent, const char* name, f32 value) { putF32(field(parent, name, 0x10), value); }
void setBool(Node& parent, const char* name, bool value) { field(parent, name, 0).value = {u8(value)}; }

void setVec3(Node& parent, const char* name, core::Vec3 v) {
    Node& n = field(parent, name, 0x30);
    n.value.resize(12);
    const f32 values[] = {v.x, v.y, v.z};
    std::memcpy(n.value.data(), values, sizeof(values));
}

Node& array(Node& parent, const char* name) {
    Node& a = field(parent, name, 0x20, 0x14);
    a.flags |= 0x10;
    a.arrayHeader[8] = 1;  // shipped reflection arrays' 13-byte header
    a.children.clear();
    a.elements.clear();
    a.value.clear();

    return a;
}

reflx::View viewOf(const Node& n) { return reflx::View({}, &n, {}, nullptr); }

// An array of u8 elements, readable back through the in-memory profile (View::byteElement reads an
// unparsed node's bytes only with an element size of 1)
void bytesSet(Node& a, const std::vector<u8>& bytes) {
    a.elementSize = 1;
    a.elements.resize(bytes.size());
    for (size_t i = 0; i < bytes.size(); ++i) a.elements[i] = i;
    a.value = bytes;
}

// An array of i32 elements (type 5), read back as View::keyElement's raw u32 (no reference at their
// offsets)
void i32sSet(Node& a, const std::vector<i32>& values) {
    a.elementSize = 4;
    a.elements.resize(values.size());
    a.value.resize(values.size() * 4);
    for (size_t i = 0; i < values.size(); ++i) {
        a.elements[i] = i * 4;
        for (u32 b = 0; b < 4; b++) a.value[i * 4 + b] = u8(u32(values[i]) >> (8 * b));
    }
}

// An array of u32 (type 6) elements as the shipped profiles have them (flags 0x14, the header's
// byte 8 at 1)
void u32sSet(Node& parent, const char* name, const std::vector<u32>& values) {
    Node& a = field(parent, name, 6, 0x14);
    a.flags |= 0x10;
    a.arrayHeader[8] = 1;
    a.children.clear();
    std::vector<i32> v(values.begin(), values.end());
    i32sSet(a, v);
}

// 0x101C6FB0 registers PlayerManagerSave.characters as a vector of CharacterSave,
// not a packed byte array. CharacterSave's sole field is seen (0x101C6740).
void charactersSet(Node& profile, const std::vector<u8>& seen) {
    Node& manager = objectField(profile, "playerManager", "rabbids_save::PlayerManagerSave");
    Node& characters = array(manager, "characters");
    characters.type = 0x20;
    for (u8 value : seen) {
        Node character = makeNode("rabbids_save::CharacterSave", 0x20, 4);
        setBool(character, "seen", value != 0);
        characters.children.push_back(std::move(character));
    }
}

Node sequenceNode(u32 key, const SaveManager::SequencerRecord& r) {
    Node n = makeNode("rabbids_save::SequencerLD", 0x20, 4);
    setKey(objectField(n, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
    setBool(n, "complete", r.complete);
    bytesSet(field(n, "details", 2, 0x14), r.details);

    return n;
}

Node doorNode(u32 key, const SaveManager::DoorRecord& r) {
    Node n = makeNode("rabbids_save::Door", 0x20, 4);
    setKey(objectField(n, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
    field(n, "state", 2).value = {u8(r.state)};
    setU32(n, "unlockedBlockers", r.unlockedBlockers);
    setI32(n, "code", r.digicodeUnlockNumber);

    return n;
}

Node flagNode(const char* className, u32 key, const char* name, bool value) {
    Node n = makeNode(className, 0x20, 4);
    setKey(objectField(n, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
    setBool(n, name, value);
    return n;
}

// 0x101BDDF0 (on the save manager, after 0x101BB790's 0x101BAFB0): every item of the player
// state's inventory layout (+0xB9C, count +0xBA0, 0xC bytes {type, count, countMax}) that is a
// torch, 0x1F7 (on) or 0x1F6 (off), gets count and countMax 99: a new survivor's torch is full
void zd_RebirthTorchesFill(Node& state) {
    Node* items = find(objectField(state, "inventoryLayout", "rabbids_save::InventoryLayout"), "items");
    if (!items) return;
    for (Node& item : items->children) {
        const i32 type = viewOf(item).i32Field("type").value_or(-1);
        if (type != 0x1F7 && type != 0x1F6) continue;
        setI32(item, "countMax", 99);
        setI32(item, "count", 99);
    }
}

void note(const char* message) {
    zd_FlowEvent e{zd_FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "%s", message);
    zd_FlowLogAdd(e);
}
}  // namespace rabbids::save_detail
