// ActionNatives: the ACT_* natives of the AI function table (Abi/AiFunctionTable.h) that the
// gamecode calls on an action kit component (Actions/ActionModifier.h): the current action node
// (ACT_Cur*), a node by its handle (ACT_Node*), the component's tree and variables (ACT_Tree*),
// the kit's actions and their items (ACT_Action*, ACT_Item*) and the signals the anims crossed
// this frame (ACT_CurSignal*). Each native is a thin wrapper over the component, its tree and its
// nodes; the address of the exe routine it mirrors is in its first comment line. Every handle
// that isn't the component's gives the default and changes nothing (the exe dereferences it).

#include "Actions/ActionNatives.h"

#include <bit>

#include "Actions/Action.h"
#include "Actions/ActionModifier.h"
#include "Actions/Tree/NodeAction.h"
#include "Actions/Tree/Tree.h"
#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"

namespace LyN::Actions {

namespace {

// The bone the magic box follows (its position is the move ACT_MBFinalPosGet reports, 0x7FBFA0)
constexpr u32 kMagicBoxBoneHash = 0x9D9EEAFFu;

// ACT_NodeAdd's result without a kit: 0x00000000FFFFFFFF (0x7FE380)
constexpr i64 kNodeAddWithoutKit = 0xFFFFFFFF;

// A sound signal's m_flags bit 2: stop on out (0x7F9630, 0xCB0534)
constexpr u32 kSoundFlagStopOnOut = 2;

Modifier* kitOf(MDF* mdf) { return LyN::Objects::modifierOf<Modifier>(mdf, kComponent); }

// 0x75BAB0: 0 is the component's tree, anything else a tree's address (an item's, from
// ACT_TreeGet)
Tree* treeOf(Modifier& modifier, i64 tree) {
    if (tree == 0) return &modifier.tree();

    return modifier.tree().itemTree(reinterpret_cast<const void*>(uintptr_t(tree)));
}

Node* nodeOf(Tree* tree, i64 node) {
    Node* candidate = reinterpret_cast<Node*>(uintptr_t(node));

    return tree && candidate && tree->owns(candidate) ? candidate : nullptr;
}

NodeAction* actionNodeOf(MDF* kit, i64 tree, i64 node) {
    Modifier* modifier = kitOf(kit);
    Node* treeNode = modifier ? nodeOf(treeOf(*modifier, tree), node) : nullptr;

    return treeNode && treeNode->type == Node::kAction ? static_cast<NodeAction*>(treeNode) : nullptr;
}

const Action* actionOf(Modifier& modifier, i64 action) {
    return u64(action) < kActionSlots ? modifier.table().actions[size_t(action)] : nullptr;
}

// The signals the anims crossed (Actions/ActionSignals.h). The exe finds the list (0x787100) and
// reads the index-th signal without a check; here a list or index that isn't there gives 0.
const CurSignal* curSignalOf(MDF* kit, i64 list, i64 index) {
    const Modifier* modifier = kitOf(kit);
    const auto* signalList = modifier ? modifier->signals().list(u32(list)) : nullptr;

    return signalList && u64(index) < signalList->size() ? (*signalList)[size_t(index)].get() : nullptr;
}

}  // namespace

void ACT_CurMBMoveGet(MDF* kit, Gear::Vec3* out) {
    // 0x7F7730: the current action node's (+0x10B4) magic-box move over its last goForward, the T
    // row of its +0x50 (in the object's axes while the magic box doesn't turn). [I] The exe reads
    // through a null node; nothing is written without one here.
    Modifier* modifier = kitOf(kit);
    if (!modifier || !modifier->currentNode) return;

    const Gear::Mat4& magicBox = modifier->currentNode->mb;
    *out = {magicBox.m[12], magicBox.m[13], magicBox.m[14]};
}

void ACT_CurMBRotGet(MDF* kit, Gear::Vec3* out) {
    // 0x7F7880: the current action node's magic-box turn, the Y row of its +0x50 (where the turn
    // takes the object's forward axis). [I] Nothing written without a node, as ACT_CurMBMoveGet.
    Modifier* modifier = kitOf(kit);
    if (!modifier || !modifier->currentNode) return;

    const Gear::Mat4& magicBox = modifier->currentNode->mb;
    *out = {magicBox.m[4], magicBox.m[5], magicBox.m[6]};
}

i64 ACT_CurFinished(MDF* kit) {
    // 0x7F7020: +0x10B4 -> +0xAB. As the other current-node natives, tolerate no node [I, T201].
    Modifier* modifier = kitOf(kit);
    const Node* current = modifier ? modifier->currentNode : nullptr;

    return (current && current->type == Node::kAction && static_cast<const NodeAction*>(current)->finished) ? 1 : 0;
}

i64 ACT_CurGet(MDF* kit) {
    // 0x7F71A0: +0x10B4 -> +0xA6, 0xFFFF becomes -1. No node returns -1 [I, T201].
    Modifier* modifier = kitOf(kit);
    const Node* current = modifier ? modifier->currentNode : nullptr;
    if (!current || current->type != Node::kAction) return -1;

    const u16 number = static_cast<const NodeAction*>(current)->number;

    return number == NodeAction::kNoAction ? -1 : i64(number);
}

i64 ACT_CurIsBlending(MDF* kit) {
    // 0x7F75F0 -> 0x77BCB0: the current action node (+0x10B4) has a father of type 6. [I] The exe
    // reads through a null node; 0 without one here.
    Modifier* modifier = kitOf(kit);
    if (!modifier || !modifier->currentNode) return 0;

    const Node* currentFather = modifier->currentNode->father;

    return currentFather && currentFather->type == Node::kBlend ? 1 : 0;
}

f32 ACT_ItemSpeedGet(MDF* kit, i64 action, i64 item) {
    // 0x7FB660: the kit's action (+0x38 + action·4), its item (+8 + item·0x18): 0x836830 (the
    // track list's +0x10, m_speed; 0 without one) × the item's +0x14, f32_FreqMul. [I] The exe
    // doesn't test the indices; 0 for one that's out of range here.
    Modifier* modifier = kitOf(kit);
    const Action* actionRecord = modifier ? actionOf(*modifier, action) : nullptr;
    if (!actionRecord || u64(item) >= actionRecord->items.size()) return 0.0f;

    const Item& actionItem = actionRecord->items[size_t(item)];
    const f32 speed = actionItem.trl ? actionItem.trl->speed() : 0.0f;

    return speed * actionItem.freqMul;
}

void ACT_NodeMBMoveGet(MDF* kit, i64 tree, i64 node, Gear::Vec3* out) {
    // 0x830570: the node's +0x80..+0x88 (the T row of its magic box, +0x50). [I] Nothing written
    // for a node that isn't the tree's (the exe reads through it).
    Modifier* modifier = kitOf(kit);
    const Node* treeNode = modifier ? nodeOf(treeOf(*modifier, tree), node) : nullptr;
    if (!treeNode || !out) return;

    *out = {treeNode->mb.m[12], treeNode->mb.m[13], treeNode->mb.m[14]};
}

void ACT_MBFinalPosGet(MDF* kit, i64 action, i64 item, Gear::Vec3* out) {
    // 0x7FBFA0: for an item that plays a track list, the magic box's (the bone 0x9D9EEAFF) position
    // at the end of its animation (the track list's duration, not the item's range; 0x6E9490 ->
    // 0x6E3BB0 -> 0x6E2C40, the bone's own channels); nothing for an item with a tree. [I] A
    // skeleton without the bone leaves `out` as it was (the exe copies an uninitialised matrix).
    Modifier* modifier = kitOf(kit);
    const Action* actionRecord = modifier ? actionOf(*modifier, action) : nullptr;
    if (!actionRecord || u64(item) >= actionRecord->items.size()) return;

    const Item& actionItem = actionRecord->items[size_t(item)];
    if (!actionItem.trlKey || !actionItem.trl || !actionItem.trl->hasAnimation() || !modifier->skeletonModifier()) {
        return;
    }

    const LyN::Skeleton::Skeleton& skeleton = modifier->skeletonModifier()->skeleton();
    const int bone = skeleton.find(kMagicBoxBoneHash);
    if (bone < 0 || !skeleton.edge()) return;

    const Gear::Mat4 pose =
        magicBoxSample(actionItem.trl->animation(), *skeleton.edge(), actionItem.trl->duration(), u32(bone));
    *out = {pose.m[12], pose.m[13], pose.m[14]};
}

i64 ACT_ActionItemBonePosGet(MDF* kit, i64 action, i64 item, f32 time, i64 bone, Gear::Mat4* out) {
    // 0x7F67A0: the item's track list (its +8 + item × 0x18 slot) played from its span's start
    // (0x8368F0: 0, or with the item's byte +0x10 not 0xFF and the track list's signals (m_Flags
    // 2), the time of that signal of list 60000) plus `time`, the bone found by its hash in the
    // kit's skeleton (+0xFEC, 0x635660) and its channels evaluated alone (0x6E9490 -> 0x6E3BB0 ->
    // 0x6E2C40, as the magic box's). [I] A skeleton without the bone leaves `out` as it was (the
    // exe copies an uninitialised matrix); a tree item (no track list) returns 0 as the exe's does
    Modifier* modifier = kitOf(kit);
    const Action* actionRecord = modifier ? actionOf(*modifier, action) : nullptr;
    if (!actionRecord || u64(item) >= actionRecord->items.size()) return 0;

    const Item& actionItem = actionRecord->items[size_t(item)];
    if (!actionItem.trlKey || !actionItem.trl) return 0;

    const f32 start = actionItem.range().start;
    if (!actionItem.trl->hasAnimation() || !modifier->skeletonModifier()) return 1;

    const LyN::Skeleton::Skeleton& skeleton = modifier->skeletonModifier()->skeleton();
    const int boneIndex = skeleton.find(u32(bone));
    if (boneIndex < 0 || !skeleton.edge()) return 1;

    *out = magicBoxSample(actionItem.trl->animation(), *skeleton.edge(), start + time, u32(boneIndex));

    return 1;
}

i64 ACT_NodeActionGet(MDF* kit, i64 tree, i64 node) {
    // 0x7FD6B0: the action's number, −1 for none
    const NodeAction* actionNode = actionNodeOf(kit, tree, node);
    if (!actionNode) return -1;

    return actionNode->number == NodeAction::kNoAction ? -1 : i64(actionNode->number);
}

void ACT_NodeActionSet(MDF* kit, i64 tree, i64 node, i64 action, i64 flags) {
    // 0x7FDF60 -> 0x77BE50
    if (NodeAction* actionNode = actionNodeOf(kit, tree, node)) actionNode->actionSet(u32(action), u32(flags));
}

void ACT_CurSet(MDF* kit, i64 action, i64 flags) {
    // 0x7F8080
    Modifier* modifier = kitOf(kit);
    Node* current = modifier ? modifier->currentNode : nullptr;
    if (current && current->type == Node::kAction) {
        static_cast<NodeAction*>(current)->actionSet(u32(action), u32(flags));
    }
}

void ACT_NodeActionSpeedSet(MDF* kit, i64 tree, i64 node, f32 speed) {
    // 0x82F290: ignored for a speed of 0
    if (speed == 0.0f) return;

    if (NodeAction* actionNode = actionNodeOf(kit, tree, node)) actionNode->speedSet(speed);
}

i64 ACT_NodeAdd(MDF* kit, i64 tree, i64 type, i64 parent) {
    // 0x7FE380: a node in the tree under `parent` (found by its handle, 0x6E8330), or the root for
    // parent 0; 0 when the parent isn't the tree's; 0x00000000FFFFFFFF without a kit
    Modifier* modifier = kitOf(kit);
    if (!modifier) return kNodeAddWithoutKit;

    Tree* nodeTree = treeOf(*modifier, tree);
    if (!nodeTree) return 0;

    Node* parentNode = nullptr;
    if (parent != 0) {
        parentNode = nodeOf(nodeTree, parent);
        if (!parentNode || !nodeTree->nodeByHandle(parentNode->handle)) return 0;
    }

    Node* added = nodeTree->nodeAdd(u32(type), parentNode);

    return added ? i64(reinterpret_cast<uintptr_t>(added)) : 0;
}

f32 ACT_NodeRatioGet(MDF* kit, i64 tree, i64 node) {
    // 0x800A80: the node's +0x18, −1 without a kit. [I] A node that isn't the tree's reads −1 (the
    // exe dereferences it)
    Modifier* modifier = kitOf(kit);
    const Node* treeNode = modifier ? nodeOf(treeOf(*modifier, tree), node) : nullptr;

    return treeNode ? treeNode->ratio : -1.0f;
}

void ACT_NodeRatioSet(MDF* kit, i64 tree, i64 node, f32 ratio) {
    // 0x831420: the node's vt+0x24
    Modifier* modifier = kitOf(kit);
    if (Node* treeNode = modifier ? nodeOf(treeOf(*modifier, tree), node) : nullptr) treeNode->setRatio(ratio);
}

void ACT_TreeClear(MDF* kit) {
    // 0x8011F0: the component's tree (0x6E7850)
    if (Modifier* modifier = kitOf(kit)) modifier->tree().clear();
}

i64 ACT_TreeGet(MDF* kit, i64 node, i64 item) {
    // 0x832050: the tree of the node's item node `item` (its +0x3C list, + 0xA8)
    Modifier* modifier = kitOf(kit);
    if (!modifier) return -1;

    Node* treeNode = nodeOf(&modifier->tree(), node);
    if (!treeNode || u64(item) >= treeNode->children.size() || treeNode->children[size_t(item)]->type != Node::kItem) {
        return -1;
    }

    return i64(reinterpret_cast<uintptr_t>(&static_cast<NodeItem*>(treeNode->children[size_t(item)])->itemTree));
}

i64 ACT_ActionCustomBitGet(MDF* kit, i64 action, i64 item) {
    // 0x7F5AB0: the item's u16_CustomFlags
    Modifier* modifier = kitOf(kit);
    const Action* actionRecord = modifier ? actionOf(*modifier, action) : nullptr;
    if (!actionRecord || u64(item) >= actionRecord->items.size()) return 0;

    return actionRecord->items[size_t(item)].customFlags;
}

i64 ACT_ActionExists(MDF* kit, i64 action) {
    // 0x7F60D0: a slot below 1000 with an action
    Modifier* modifier = kitOf(kit);

    return modifier && actionOf(*modifier, action) ? 1 : 0;
}

void ACT_CurActionNodeSet(MDF* kit, i64 node) {
    // 0x7F6D70: the component's current action node (+0x10B4)
    if (Modifier* modifier = kitOf(kit)) modifier->currentNode = reinterpret_cast<Node*>(uintptr_t(node));
}

void ACT_TreeVarFloatSet(MDF* kit, i64 tree, i64 key, f32 value) {
    // 0x801B30: the variable's value word, whatever its type
    Modifier* modifier = kitOf(kit);
    Tree* variableTree = modifier ? treeOf(*modifier, tree) : nullptr;
    if (TreeData::Variable* variable = variableTree ? variableTree->variable(u32(key)) : nullptr) {
        variable->value[0] = std::bit_cast<u32>(value);
    }
}

i64 ACT_NodeActionIsFinished(MDF* kit, i64 tree, i64 node) {
    // 0x7FD8E0: +0xAB
    const NodeAction* actionNode = actionNodeOf(kit, tree, node);

    return actionNode && actionNode->finished ? 1 : 0;
}

i64 ACT_NodeActionIsTransition(MDF* kit, i64 tree, i64 node) {
    // 0x7FDAE0: +0xAA
    const NodeAction* actionNode = actionNodeOf(kit, tree, node);

    return actionNode && actionNode->isTransition ? 1 : 0;
}

i64 ACT_NodeActionNextGet(MDF* kit, i64 tree, i64 node) {
    // 0x7FDD20: +0xA8 as an unsigned word (0xFFFF for none, not −1)
    const NodeAction* actionNode = actionNodeOf(kit, tree, node);

    return actionNode ? i64(actionNode->next) : 0;
}

i64 ACT_TreeVarExists(MDF* kit, i64 tree, i64 key) {
    // 0x801750
    Modifier* modifier = kitOf(kit);
    Tree* variableTree = modifier ? treeOf(*modifier, tree) : nullptr;

    return variableTree && variableTree->variable(u32(key)) ? 1 : 0;
}

i64 ACT_ItemCurGet(MDF* kit) {
    // 0x7FAF90: the current action node's (+0x10B4) current item (+0xA4), −1 for none
    Modifier* modifier = kitOf(kit);
    Node* current =
        modifier ? nodeOf(&modifier->tree(), i64(reinterpret_cast<uintptr_t>(modifier->currentNode))) : nullptr;

    if (!current || current->type != Node::kAction) return -1;

    const u8 currentItem = static_cast<NodeAction*>(current)->curItem;

    return currentItem == NodeAction::kNoItem ? -1 : i64(currentItem);
}

i64 ACT_ActionItemsNbGet(MDF* kit, i64 action) {
    // 0x7F6A30: the action's item count (the byte at +4; the exe returns it in AL alone)
    Modifier* modifier = kitOf(kit);
    const Action* actionRecord = modifier ? actionOf(*modifier, action) : nullptr;

    return actionRecord ? i64(actionRecord->items.size()) : 0;
}

void ACT_KitMerge(MDF* kit, MDF* source, i64 flags, i64 from, i64 to) {
    // 95, 0x7FBC10 -> 0x8062D0 on the kit component, with the source component
    Modifier* modifier = kitOf(kit);
    const Modifier* sourceModifier = kitOf(source);
    if (!modifier || !sourceModifier || from < 0) return;

    modifier->merge(*sourceModifier, u32(flags), u32(from), to < 0 ? 0 : u32(to));
}

f32 ACT_ActionDurationGet(MDF* kit, i64 action, i64 item) {
    // 1956, 0x7F5EE0: every item's (0x8071F0) with item -1, else that item's (0x8367B0): its
    // repeats × (its span's end − start) / f32_FreqMul, 0 for a speed at most 0. The span
    // (0x8368F0, Item::range): the item's span, its track list's duration from 0 or the signal of list
    // 60000 its byte +0x10 names (with the track list's flag 2); [I] a tree item's (its root's vt+0x20)
    // isn't mirrored: 0 for a tree item
    Modifier* modifier = kitOf(kit);
    const Action* actionRecord = modifier ? actionOf(*modifier, action) : nullptr;
    if (!actionRecord) return 0.0f;

    auto length = [](const Item& actionItem) {
        const Item::Range span = actionItem.range();
        if (actionItem.freqMul <= 0.0f) return 0.0f;

        return (f32(actionItem.repeats) * (span.end - span.start)) / actionItem.freqMul;
    };

    if (item == -1) {
        f32 sum = 0.0f;
        for (const Item& actionItem : actionRecord->items) sum = length(actionItem) + sum;

        return sum;
    }

    return u64(item) < actionRecord->items.size() ? length(actionRecord->items[size_t(item)]) : 0.0f;
}

// --- The signals the anims crossed (Actions/ActionSignals.h; curSignalOf above). ---

i64 ACT_CurNumSignalsGet(MDF* kit, i64 list) {
    // 0x7F7BB0: the list's count, 0 without the list
    const Modifier* modifier = kitOf(kit);
    const auto* signalList = modifier ? modifier->signals().list(u32(list)) : nullptr;

    return signalList ? i64(signalList->size()) : 0;
}

i64 ACT_CurSignalIdIdGet(MDF* kit, i64 list, i64 index) {
    // 0x7F9880 (the same native as ACT_CurSignalSoundModifierRankGet): the data's first word, a
    // type-0 signal's id
    const CurSignal* curSignal = curSignalOf(kit, list, index);

    return curSignal ? i64(curSignal->signal->id) : 0;
}

i64 ACT_CurSignalTypeGet(MDF* kit, i64 list, i64 index) {
    // 0x7F9CD0: +0xC
    const CurSignal* curSignal = curSignalOf(kit, list, index);

    return curSignal ? i64(i32(curSignal->signal->type)) : 0;
}

f32 ACT_CurSignalWeightGet(MDF* kit, i64 list, i64 index) {
    // 0x7F9ED0: +0x20
    const CurSignal* curSignal = curSignalOf(kit, list, index);

    return curSignal ? curSignal->weight : 0.0f;
}

f32 ACT_CurSignalLengthGet(MDF* kit, i64 list, i64 index) {
    // 0x7F8D30: the copied signal's +4, its m_length
    const CurSignal* curSignal = curSignalOf(kit, list, index);

    return curSignal ? curSignal->signal->length : 0.0f;
}

i64 ACT_CurSignalFlagsGet(MDF* kit, i64 list, i64 index) {
    // 0x7F88F0: +0x18 (1 in, 2 out, 4 cut)
    const CurSignal* curSignal = curSignalOf(kit, list, index);

    return curSignal ? i64(curSignal->flags) : 0;
}

i64 ACT_CurSignalInvokingActionGet(MDF* kit, i64 list, i64 index) {
    // 0x7F8B20: the u16 at +0x24
    const CurSignal* curSignal = curSignalOf(kit, list, index);

    return curSignal ? i64(curSignal->invokingAction) : 0;
}

i64 ACT_CurSignalSoundIdGet(MDF* kit, i64 list, i64 index) {
    // 0x7F93F0: the sound data's +0xC, m_soundId
    const CurSignal* curSignal = curSignalOf(kit, list, index);

    return curSignal ? i64(curSignal->signal->soundId) : 0;
}

i64 ACT_CurSignalSoundIsStopOnOut(MDF* kit, i64 list, i64 index) {
    // 0x7F9630: m_flags (+8) & 2 (0xCB0534)
    const CurSignal* curSignal = curSignalOf(kit, list, index);

    return curSignal && (curSignal->signal->flags & kSoundFlagStopOnOut) ? 1 : 0;
}

i64 ACT_CurSignalSoundModifierRankGet(MDF* kit, i64 list, i64 index) {
    // 0x7F9880: the sound data's +4, m_mdfRank (a type-0 signal's id sits there too)
    const CurSignal* curSignal = curSignalOf(kit, list, index);

    return curSignal ? i64(curSignal->signal->id) : 0;
}

i64 ACT_CurSignalSoundChannelGet(MDF* kit, i64 list, i64 index) {
    // Table slot 2705, called by SoundAction at DLL 0x1024D9EA.
    const CurSignal* signal = curSignalOf(kit, list, index);

    return signal ? i64(signal->signal->channel) : 0;
}

i64 ACT_CurSignalSoundBankGet(MDF* kit, i64 list, i64 index) {
    // 0x7F8F70: the sound data's +8, m_soundBank
    const CurSignal* curSignal = curSignalOf(kit, list, index);

    return curSignal ? i64(curSignal->signal->soundBank) : 0;
}

}  // namespace LyN::Actions
