#include "act/natives.h"

#include <bit>

#include "act/modifier.h"
#include "act/node_action.h"
#include "act/node_item.h"
#include "core/log.h"
#include "obj/game_object.h"

namespace act {

namespace {

Modifier* kitOf(zd_MDF* m) { return obj::modifierOf<Modifier>(m, kComponent); }

// 0x75BAB0: 0 is the component's tree, anything else a tree's address (an item's, from
// ACT_TreeGet)
Tree* treeOf(Modifier& k, i64 tree) {
    if (tree == 0) return &k.tree();
    return k.tree().itemTree(reinterpret_cast<const void*>(uintptr_t(tree)));
}

Node* nodeOf(Tree* t, i64 node) {
    Node* n = reinterpret_cast<Node*>(uintptr_t(node));
    return t && n && t->owns(n) ? n : nullptr;
}

NodeAction* actionNodeOf(zd_MDF* kit, i64 tree, i64 node) {
    Modifier* k = kitOf(kit);
    Node* n = k ? nodeOf(treeOf(*k, tree), node) : nullptr;
    return n && n->type == Node::kAction ? static_cast<NodeAction*>(n) : nullptr;
}

const Action* actionOf(Modifier& k, i64 action) {
    return u64(action) < kActionSlots ? k.table().actions[size_t(action)] : nullptr;
}

}  // namespace

void ACT_MBFinalPosGet(zd_MDF* kit, i64 action, i64 item, core::Vec3* out) {
    // 0x7FBFA0: for an item that plays a track list, the magic box's (joint 0x9D9EEAFF) position at
    // its end (0x6E9490); nothing for an item with a tree
    Modifier* k = kitOf(kit);
    const Action* a = k ? actionOf(*k, action) : nullptr;
    if (!a || u64(item) >= a->items.size() || !a->items[size_t(item)].trlKey) return;
    static bool warned = false;
    if (!warned) LOG_WARN("ACT_MBFinalPosGet: the magic box of a track list item (root motion) isn't implemented");
    warned = true;
    (void)out;
}

i64 ACT_NodeActionGet(zd_MDF* kit, i64 tree, i64 node) {
    // 0x7FD6B0: the action's number, −1 for none
    const NodeAction* n = actionNodeOf(kit, tree, node);
    if (!n) return -1;
    return n->number == 0xFFFF ? -1 : i64(n->number);
}

void ACT_NodeActionSet(zd_MDF* kit, i64 tree, i64 node, i64 action, i64 flags) {
    // 0x7FDF60 -> 0x77BE50
    if (NodeAction* n = actionNodeOf(kit, tree, node)) n->actionSet(u32(action), u32(flags));
}

void ACT_NodeActionSpeedSet(zd_MDF* kit, i64 tree, i64 node, f32 speed) {
    // 0x82F290: ignored for a speed of 0
    if (speed == 0.0f) return;
    if (NodeAction* n = actionNodeOf(kit, tree, node)) n->speedSet(speed);
}

i64 ACT_NodeAdd(zd_MDF* kit, i64 tree, i64 type, i64 parent) {
    // 0x7FE380: a node in the tree under `parent` (found by its handle, 0x6E8330), or the root for
    // parent 0; 0 when the parent isn't the tree's; 0x00000000FFFFFFFF without a kit
    Modifier* k = kitOf(kit);
    if (!k) return i64(u32(-1));
    Tree* t = treeOf(*k, tree);
    if (!t) return 0;
    Node* p = nullptr;
    if (parent != 0) {
        p = nodeOf(t, parent);
        if (!p || !t->nodeByHandle(p->handle)) return 0;
    }
    Node* n = t->nodeAdd(u32(type), p);
    return n ? i64(reinterpret_cast<uintptr_t>(n)) : 0;
}

void ACT_NodeRatioSet(zd_MDF* kit, i64 tree, i64 node, f32 ratio) {
    // 0x831420: the node's vt+0x24
    Modifier* k = kitOf(kit);
    if (Node* n = k ? nodeOf(treeOf(*k, tree), node) : nullptr) n->setRatio(ratio);
}

void ACT_TreeClear(zd_MDF* kit) {
    // 0x8011F0: the component's tree (0x6E7850)
    if (Modifier* k = kitOf(kit)) k->tree().clear();
}

i64 ACT_TreeGet(zd_MDF* kit, i64 node, i64 item) {
    // 0x832050: the tree of the node's item node `item` (its +0x3C list, + 0xA8)
    Modifier* k = kitOf(kit);
    if (!k) return -1;
    Node* n = nodeOf(&k->tree(), node);
    if (!n || u64(item) >= n->children.size() || n->children[size_t(item)]->type != Node::kItem) return -1;
    return i64(reinterpret_cast<uintptr_t>(&static_cast<NodeItem*>(n->children[size_t(item)])->itemTree));
}

i64 ACT_ActionCustomBitGet(zd_MDF* kit, i64 action, i64 item) {
    // 0x7F5AB0: the item's u16_CustomFlags
    Modifier* k = kitOf(kit);
    const Action* a = k ? actionOf(*k, action) : nullptr;
    if (!a || u64(item) >= a->items.size()) return 0;
    return a->items[size_t(item)].customFlags;
}

i64 ACT_ActionExists(zd_MDF* kit, i64 action) {
    // 0x7F60D0: a slot below 1000 with an action
    Modifier* k = kitOf(kit);
    return k && actionOf(*k, action) ? 1 : 0;
}

void ACT_CurActionNodeSet(zd_MDF* kit, i64 node) {
    // 0x7F6D70: the component's current action node (+0x10B4)
    if (Modifier* k = kitOf(kit)) k->currentNode = reinterpret_cast<Node*>(uintptr_t(node));
}

void ACT_TreeVarFloatSet(zd_MDF* kit, i64 tree, i64 key, f32 value) {
    // 0x801B30: the variable's value word, whatever its type
    Modifier* k = kitOf(kit);
    Tree* t = k ? treeOf(*k, tree) : nullptr;
    if (TreeData::Variable* v = t ? t->variable(u32(key)) : nullptr) v->value[0] = std::bit_cast<u32>(value);
}

i64 ACT_NodeActionIsFinished(zd_MDF* kit, i64 tree, i64 node) {
    // 0x7FD8E0: +0xAB
    const NodeAction* n = actionNodeOf(kit, tree, node);
    return n && n->finished ? 1 : 0;
}

i64 ACT_NodeActionIsTransition(zd_MDF* kit, i64 tree, i64 node) {
    // 0x7FDAE0: +0xAA
    const NodeAction* n = actionNodeOf(kit, tree, node);
    return n && n->isTransition ? 1 : 0;
}

i64 ACT_NodeActionNextGet(zd_MDF* kit, i64 tree, i64 node) {
    // 0x7FDD20: +0xA8 as an unsigned word (0xFFFF for none, not −1)
    const NodeAction* n = actionNodeOf(kit, tree, node);
    return n ? i64(n->next) : 0;
}

i64 ACT_TreeVarExists(zd_MDF* kit, i64 tree, i64 key) {
    // 0x801750
    Modifier* k = kitOf(kit);
    Tree* t = k ? treeOf(*k, tree) : nullptr;
    return t && t->variable(u32(key)) ? 1 : 0;
}

}  // namespace act
