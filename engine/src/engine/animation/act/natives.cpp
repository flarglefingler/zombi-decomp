#include "act/natives.h"

#include <bit>

#include "act/magic_box.h"
#include "act/modifier.h"
#include "act/tree/node_action.h"
#include "act/tree/node_item.h"
#include "core/log.h"
#include "obj/game_object.h"
#include "skl/modifier.h"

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

void ACT_CurMBMoveGet(zd_MDF* kit, core::Vec3* out) {
    // 0x7F7730: the current action node's (+0x10B4) magic-box move over its last goForward, the T
    // row of its +0x50 (in the object's axes while the magic box doesn't turn). [I] The exe reads
    // through a null node; nothing is written without one here.
    Modifier* k = kitOf(kit);
    if (!k || !k->currentNode) return;
    const core::Mat4& m = k->currentNode->mb;
    *out = {m.m[12], m.m[13], m.m[14]};
}

void ACT_CurMBRotGet(zd_MDF* kit, core::Vec3* out) {
    // 0x7F7880: the current action node's magic-box turn, the Y row of its +0x50 (where the turn
    // takes the object's forward axis). [I] Nothing written without a node, as ACT_CurMBMoveGet.
    Modifier* k = kitOf(kit);
    if (!k || !k->currentNode) return;
    const core::Mat4& m = k->currentNode->mb;
    *out = {m.m[4], m.m[5], m.m[6]};
}

i64 ACT_CurFinished(zd_MDF* kit) {
    // 0x7F7020: +0x10B4 -> +0xAB. As the other current-node natives, tolerate no node [I, T201].
    Modifier* k = kitOf(kit);
    const Node* n = k ? k->currentNode : nullptr;
    return n && n->type == Node::kAction && static_cast<const NodeAction*>(n)->finished ? 1 : 0;
}

i64 ACT_CurGet(zd_MDF* kit) {
    // 0x7F71A0: +0x10B4 -> +0xA6, 0xFFFF becomes -1. No node returns -1 [I, T201].
    Modifier* k = kitOf(kit);
    const Node* n = k ? k->currentNode : nullptr;
    if (!n || n->type != Node::kAction) return -1;
    const u16 number = static_cast<const NodeAction*>(n)->number;
    return number == 0xFFFF ? -1 : i64(number);
}

i64 ACT_CurIsBlending(zd_MDF* kit) {
    // 0x7F75F0 -> 0x77BCB0: the current action node (+0x10B4) has a father of type 6. [I] The exe
    // reads through a null node; 0 without one here.
    Modifier* k = kitOf(kit);
    if (!k || !k->currentNode) return 0;
    const Node* f = k->currentNode->father;
    return f && f->type == Node::kBlend ? 1 : 0;
}

f32 ACT_ItemSpeedGet(zd_MDF* kit, i64 action, i64 item) {
    // 0x7FB660: the kit's action (+0x38 + action·4), its item (+8 + item·0x18): 0x836830 (the
    // track list's +0x10, m_speed; 0 without one) × the item's +0x14, f32_FreqMul. [I] The exe
    // doesn't test the indices; 0 for one that's out of range here.
    Modifier* k = kitOf(kit);
    const Action* a = k ? actionOf(*k, action) : nullptr;
    if (!a || u64(item) >= a->items.size()) return 0.0f;
    const Item& it = a->items[size_t(item)];
    const f32 speed = it.trl ? it.trl->speed() : 0.0f;
    return speed * it.freqMul;
}

void ACT_NodeMBMoveGet(zd_MDF* kit, i64 tree, i64 node, core::Vec3* out) {
    // 0x830570: the node's +0x80..+0x88 (the T row of its magic box, +0x50). [I] Nothing written
    // for a node that isn't the tree's (the exe reads through it).
    Modifier* k = kitOf(kit);
    const Node* n = k ? nodeOf(treeOf(*k, tree), node) : nullptr;
    if (!n || !out) return;
    *out = {n->mb.m[12], n->mb.m[13], n->mb.m[14]};
}

void ACT_MBFinalPosGet(zd_MDF* kit, i64 action, i64 item, core::Vec3* out) {
    // 0x7FBFA0: for an item that plays a track list, the magic box's (the bone 0x9D9EEAFF) position
    // at the end of its animation (the track list's duration, not the item's range; 0x6E9490 ->
    // 0x6E3BB0 -> 0x6E2C40, the bone's own channels); nothing for an item with a tree. [I] A
    // skeleton without the bone leaves `out` as it was (the exe copies an uninitialised matrix).
    Modifier* k = kitOf(kit);
    const Action* a = k ? actionOf(*k, action) : nullptr;
    if (!a || u64(item) >= a->items.size()) return;
    const Item& it = a->items[size_t(item)];
    if (!it.trlKey || !it.trl || !it.trl->hasAnimation() || !k->skeletonModifier()) return;
    const skl::Skeleton& s = k->skeletonModifier()->skeleton();
    const int bone = s.find(0x9D9EEAFFu);
    if (bone < 0 || !s.edge()) return;
    const core::Mat4 m = magicBoxSample(it.trl->animation(), *s.edge(), it.trl->duration(), u32(bone));
    *out = {m.m[12], m.m[13], m.m[14]};
}

i64 ACT_ActionItemBonePosGet(zd_MDF* kit, i64 action, i64 item, f32 time, i64 bone, core::Mat4* out) {
    // 0x7F67A0: the item's track list (its +8 + item × 0x18 slot) played from its span's start
    // (0x8368F0: 0, or with the item's byte +0x10 not 0xFF and the track list's signals (m_Flags
    // 2), the time of that signal of list 60000) plus `time`, the bone found by its hash in the
    // kit's skeleton (+0xFEC, 0x635660) and its channels evaluated alone (0x6E9490 -> 0x6E3BB0 ->
    // 0x6E2C40, as the magic box's). [I] A skeleton without the bone leaves `out` as it was (the
    // exe copies an uninitialised matrix); a tree item (no track list) returns 0 as the exe's does
    Modifier* k = kitOf(kit);
    const Action* a = k ? actionOf(*k, action) : nullptr;
    if (!a || u64(item) >= a->items.size()) return 0;
    const Item& it = a->items[size_t(item)];
    if (!it.trlKey || !it.trl) return 0;
    f32 start = 0.0f;
    if (it.byte10 != 0xFF && (it.trl->flags() & 2) != 0) {
        for (const anim::SignalList& l : it.trl->signalLists()) {
            if (l.id != 60000) continue;
            if (it.byte10 < l.signals.size()) start = l.signals[it.byte10].time;
            break;
        }
    }
    if (!it.trl->hasAnimation() || !k->skeletonModifier()) return 1;
    const skl::Skeleton& s = k->skeletonModifier()->skeleton();
    const int b = s.find(u32(bone));
    if (b < 0 || !s.edge()) return 1;
    *out = magicBoxSample(it.trl->animation(), *s.edge(), start + time, u32(b));
    return 1;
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

void ACT_CurSet(zd_MDF* kit, i64 action, i64 flags) {
    // 0x7F8080
    Modifier* k = kitOf(kit);
    Node* n = k ? k->currentNode : nullptr;
    if (n && n->type == Node::kAction) static_cast<NodeAction*>(n)->actionSet(u32(action), u32(flags));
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

f32 ACT_NodeRatioGet(zd_MDF* kit, i64 tree, i64 node) {
    // 0x800A80: the node's +0x18, −1 without a kit. [I] A node that isn't the tree's reads −1 (the
    // exe dereferences it)
    Modifier* k = kitOf(kit);
    const Node* n = k ? nodeOf(treeOf(*k, tree), node) : nullptr;
    return n ? n->ratio : -1.0f;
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

i64 ACT_ItemCurGet(zd_MDF* kit) {
    // 0x7FAF90: the current action node's (+0x10B4) current item (+0xA4), −1 for none
    Modifier* k = kitOf(kit);
    Node* n = k ? nodeOf(&k->tree(), i64(reinterpret_cast<uintptr_t>(k->currentNode))) : nullptr;
    if (!n || n->type != Node::kAction) return -1;
    const u8 item = static_cast<NodeAction*>(n)->curItem;
    return item == 0xFF ? -1 : i64(item);
}

i64 ACT_ActionItemsNbGet(zd_MDF* kit, i64 action) {
    // 0x7F6A30: the action's item count (the byte at +4; the exe returns it in AL alone)
    Modifier* k = kitOf(kit);
    const Action* a = k ? actionOf(*k, action) : nullptr;
    return a ? i64(a->items.size()) : 0;
}

void ACT_KitMerge(zd_MDF* kit, zd_MDF* source, i64 flags, i64 from, i64 to) {
    // 95, 0x7FBC10 -> 0x8062D0 on the kit component, with the source component
    Modifier* k = kitOf(kit);
    const Modifier* s = kitOf(source);
    if (!k || !s || from < 0) return;
    k->merge(*s, u32(flags), u32(from), to < 0 ? 0 : u32(to));
}

f32 ACT_ActionDurationGet(zd_MDF* kit, i64 action, i64 item) {
    // 1956, 0x7F5EE0: every item's (0x8071F0) with item -1, else that item's (0x8367B0): its
    // repeats × (its span's end − start) / f32_FreqMul, 0 for a speed at most 0. The span
    // (0x8368F0): its track list's duration from 0; [I] a sub-range by signal list 60000 (its byte
    // +0x10 not 0xFF with the track list's flag 2) and a tree item's (its root's vt+0x20) aren't
    // mirrored: 0 for a tree item
    Modifier* k = kitOf(kit);
    const Action* a = k ? actionOf(*k, action) : nullptr;
    if (!a) return 0.0f;
    auto length = [](const Item& it) {
        const f32 end = it.trl ? it.trl->duration() : 0.0f;
        if (it.freqMul <= 0.0f) return 0.0f;
        return (f32(it.repeats) * (end - 0.0f)) / it.freqMul;
    };
    if (item == -1) {
        f32 sum = 0.0f;
        for (const Item& it : a->items) sum = length(it) + sum;
        return sum;
    }
    return u64(item) < a->items.size() ? length(a->items[size_t(item)]) : 0.0f;
}

// --- The signals the anims crossed (act/cur_signals.h). The exe finds the list (0x787100) and
// reads the index-th signal without a check; here a list or index that isn't there gives 0. ---

namespace {
const zd_CurSignal* curSignalOf(zd_MDF* kit, i64 list, i64 index) {
    const Modifier* k = kitOf(kit);
    const auto* v = k ? k->signals().list(u32(list)) : nullptr;
    return v && u64(index) < v->size() ? (*v)[size_t(index)].get() : nullptr;
}
}  // namespace

i64 ACT_CurNumSignalsGet(zd_MDF* kit, i64 list) {
    // 0x7F7BB0: the list's count, 0 without the list
    const Modifier* k = kitOf(kit);
    const auto* v = k ? k->signals().list(u32(list)) : nullptr;
    return v ? i64(v->size()) : 0;
}

i64 ACT_CurSignalIdIdGet(zd_MDF* kit, i64 list, i64 index) {
    // 0x7F9880 (the same native as ACT_CurSignalSoundModifierRankGet): the data's first word, a
    // type-0 signal's id
    const zd_CurSignal* s = curSignalOf(kit, list, index);
    return s ? i64(s->signal->id) : 0;
}

i64 ACT_CurSignalTypeGet(zd_MDF* kit, i64 list, i64 index) {
    // 0x7F9CD0: +0xC
    const zd_CurSignal* s = curSignalOf(kit, list, index);
    return s ? i64(i32(s->signal->type)) : 0;
}

f32 ACT_CurSignalWeightGet(zd_MDF* kit, i64 list, i64 index) {
    // 0x7F9ED0: +0x20
    const zd_CurSignal* s = curSignalOf(kit, list, index);
    return s ? s->weight : 0.0f;
}

f32 ACT_CurSignalLengthGet(zd_MDF* kit, i64 list, i64 index) {
    // 0x7F8D30: the copied signal's +4, its m_length
    const zd_CurSignal* s = curSignalOf(kit, list, index);
    return s ? s->signal->length : 0.0f;
}

i64 ACT_CurSignalFlagsGet(zd_MDF* kit, i64 list, i64 index) {
    // 0x7F88F0: +0x18 (1 in, 2 out, 4 cut)
    const zd_CurSignal* s = curSignalOf(kit, list, index);
    return s ? i64(s->flags) : 0;
}

i64 ACT_CurSignalInvokingActionGet(zd_MDF* kit, i64 list, i64 index) {
    // 0x7F8B20: the u16 at +0x24
    const zd_CurSignal* s = curSignalOf(kit, list, index);
    return s ? i64(s->invokingAction) : 0;
}

i64 ACT_CurSignalSoundIdGet(zd_MDF* kit, i64 list, i64 index) {
    // 0x7F93F0: the sound data's +0xC, m_soundId
    const zd_CurSignal* s = curSignalOf(kit, list, index);
    return s ? i64(s->signal->soundId) : 0;
}

i64 ACT_CurSignalSoundIsStopOnOut(zd_MDF* kit, i64 list, i64 index) {
    // 0x7F9630: m_flags (+8) & 2 (0xCB0534)
    const zd_CurSignal* s = curSignalOf(kit, list, index);
    return s && (s->signal->flags & 2) ? 1 : 0;
}

i64 ACT_CurSignalSoundModifierRankGet(zd_MDF* kit, i64 list, i64 index) {
    // 0x7F9880: the sound data's +4, m_mdfRank (a type-0 signal's id sits there too)
    const zd_CurSignal* s = curSignalOf(kit, list, index);
    return s ? i64(s->signal->id) : 0;
}

i64 ACT_CurSignalSoundChannelGet(zd_MDF* kit, i64 list, i64 index) {
    // Table slot 2705, called by SoundAction at DLL 0x1024D9EA.
    const zd_CurSignal* signal = curSignalOf(kit, list, index);
    return signal ? i64(signal->signal->channel) : 0;
}

i64 ACT_CurSignalSoundBankGet(zd_MDF* kit, i64 list, i64 index) {
    // 0x7F8F70: the sound data's +8, m_soundBank
    const zd_CurSignal* s = curSignalOf(kit, list, index);
    return s ? i64(s->signal->soundBank) : 0;
}

}  // namespace act
