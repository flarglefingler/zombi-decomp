#include "act/modifier.h"

#include <algorithm>

#include "core/log.h"
#include "edge/blend.h"
#include "obj/game_object.h"
#include "act/tree/node_action.h"
#include "obj/modifier_header.h"
#include "skl/modifier.h"
#include "time/time.h"

namespace act {

Modifier::Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const Kit> kit, u32 defaultSkeleton, u32 flags)
    : obj::Modifier(kComponent, fileKey, objectKey), kit_(std::move(kit)), defaultSkeleton_(defaultSkeleton),
      flags_(flags) {
    tree_.table = &table_;
    tree_.signals = &signals_;
}

Modifier::Modifier(const Modifier& o)
    : obj::Modifier(o), kit_(o.kit_), defaultSkeleton_(o.defaultSkeleton_), flags_(o.flags_) {
    tree_.table = &table_;
    tree_.signals = &signals_;
}

std::unique_ptr<Modifier> Modifier::load(const big::Library& library, u32 aciKey, u32 objectKey) {
    auto bytes = library.read(aciKey);
    if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", aciKey));
    const res::Resource aci(std::move(*bytes));
    aci.expectTag("ACI");
    // 0x806590: the 18-byte modifier header, u32 the kit (.ack, loaded by 0x806BA0 into +0x2C), u32
    // a second key (version >= 1, +0x30, 0x8080F0: not read), u32 mu32_DefaultSkl (+0x34)
    res::Reader r(aci.data());
    r.skip(18);
    const u32 kitKey = r.readU32();
    if (aci.version() >= 1) r.skip(4);
    const u32 defaultSkeleton = r.readU32();
    std::shared_ptr<const Kit> kit = kitKey ? Kit::load(library, kitKey) : nullptr;
    return std::make_unique<Modifier>(aciKey, objectKey, std::move(kit), defaultSkeleton,
                                      obj::readModifierHeader(aci).flags);
}

void Modifier::tableFromKit() {
    // 0x75B9C0
    table_ = ActionTable{};
    tableBuilt_ = true;
    if (!kit_) return;

    for (u32 i = 0; i < kActionSlots; i++) table_.actions[i] = kit_->action(i);
}

void Modifier::merge(const Modifier& source, u32 flags, u32 from, u32 to) {
    // 0x8062D0
    // A model (a kit world's object, deviations T42 (1)) never enters the world here, so its table was
    // never built; the exe's kit worlds are real worlds whose components initialise, 0x75B9C0 filling the
    // table from the kit. The source's slots come from its kit in that case [I, T293]: the
    // ravens' merge of 0x32 to 0x37 (0x10182930) from AnimalResource_Raven gives the shot raven's
    // corpse its death actions.
    const bool modelTable = !source.tableBuilt_ && source.kit_;
    std::vector<u32> replaced;  // the visitor's list (0x857EC0): every slot taken
    for (u32 i = from; i <= to && i < kActionSlots; i++) {
        const Action* sourceAction =
            modelTable ? source.kit_->action(i) : source.table_.actions[i];
        if (((flags & 1) == 0 || table_.actions[i] == nullptr) && ((flags & 2) == 0 || sourceAction != nullptr)) {
            table_.actions[i] = sourceAction;
            replaced.push_back(i);
        }
    }
    // 0x8062D0's end: the tree's root visited (+0xFF8, visitor 0xCADE24, whose action node handler
    // 0x84AC90 asks for it): every action node playing a replaced slot sets that action again at
    // once (0x77BE50(number, 4): no transition, the action from its start with the new table's)
    if (tree_.root && !replaced.empty()) {
        std::vector<NodeAction*> playing;
        std::vector<Node*> stack{tree_.root};
        while (!stack.empty()) {
            Node* n = stack.back();
            stack.pop_back();
            if (n->type == Node::kAction) {
                auto* a = static_cast<NodeAction*>(n);
                if (std::find(replaced.begin(), replaced.end(), u32(a->number)) != replaced.end()) playing.push_back(a);
            }
            for (Node* c : n->children) stack.push_back(c);
        }
        for (NodeAction* a : playing) a->actionSet(a->number, 4);
    }
    if (source.kit_ && std::find(merged_.begin(), merged_.end(), source.kit_) == merged_.end()) merged_.push_back(source.kit_);
}

void Modifier::enterWorld() {
    // 0x75B7C0 (the flags' 0x40000 / 0x100000 bits and the signals and magic-box parts aren't
    // mirrored)
    tableFromKit();
    // 0x75BC00: the skeleton, when it has an Edge skeleton
    skeleton_ = static_cast<skl::Modifier*>(owner()->modifier(skl::kComponent, defaultSkeleton_));
    if (skeleton_ && !skeleton_->skeleton().edge()) skeleton_ = nullptr;
    // The tree's skeleton (+0x8C), which its anims sample their magic box on
    tree_.skeleton = skeleton_ ? skeleton_->skeleton().edge() : nullptr;
    tree_.clear();
    // The tree gathers its signals into the component's lists (+0x1074 = +0x10A4), emptied
    // (0x786E90)
    tree_.signals = &signals_;
    currentNode = nullptr;
    signals_.clear();
    signalSounds_.clear();
    // With the header's 0x20000, the tree's own action node at its root as the current one
    // (0x6E8C10(2, 0)): the actions ACT_CurSet plays (the player camera's custom camera,
    // GPE_Camera.aci; the pickups', the rats', the cinematics').
    if (flags_ & 0x20000) currentNode = tree_.nodeAdd(Node::kAction, nullptr);
    // 0x75B7C0: then, with the runtime applied bit (+0xC & 2: 0x63EBC0 sets it from the header's bit 0,
    // not a header flag of its own), the skeleton, the kit and the node, action 0 plays at once
    // (0x77BE50(0, 0)): the ravens' and rats' idle, the pickups' first action. Without it a crow stands
    // in its bind pose (the T-pose) until an event gives it an action.
    const bool appliedFromHeader = (flags_ & 1) != 0;
    if (appliedFromHeader && skeleton_ && kit_ && currentNode)
        if (auto* node = dynamic_cast<NodeAction*>(currentNode)) node->actionSet(0, 0);
}

namespace {

// The header flags that make the root's magic box move the owner: the init turns 0x40000 into the
// component's 0x80000 and 0x100000 into its 0x200000 (0x75B7C0), which the apply tests (0x805FD3).
constexpr u32 kSignalCallbacks = 0x10000;
constexpr u32 kRootMotionTranslation = 0x40000;
constexpr u32 kRootMotionRotation = 0x100000;

// 0x7F56F0(object, magic box, translate, rotate): the move over the last goForward, in the object's
// own axes, is made on its transform. The translation first, the magic box's T row taken through the
// object's X, Y and Z rows (0x479230) onto its position; then the rotation, the magic box's 3x3
// times the object's (0x4B0D20, the row-vector product). The set is the object's matrix set
// (0x62F880 with 1, 1).
void ownerMagicBoxMove(obj::GameObject& owner, const core::Mat4& box, bool translate, bool rotate) {
    core::Mat4 matrix = owner.matrix;
    if (translate) {
        const core::Vec3 move{box.m[12], box.m[13], box.m[14]};
        for (int axis = 0; axis < 3; axis++) {
            matrix.m[12 + axis] += move.x * owner.matrix.m[axis] + move.y * owner.matrix.m[4 + axis] +
                                   move.z * owner.matrix.m[8 + axis];
        }
    }
    if (rotate) {
        for (int row = 0; row < 3; row++) {
            for (int column = 0; column < 3; column++) {
                matrix.m[row * 4 + column] = box.m[row * 4] * owner.matrix.m[column] +
                                             box.m[row * 4 + 1] * owner.matrix.m[4 + column] +
                                             box.m[row * 4 + 2] * owner.matrix.m[8 + column];
            }
        }
    }
    owner.zd_MatrixSetM44(&matrix);
}

}  // namespace

void Modifier::apply(f32) {
    // 0x805DE0, with TIME's dt (DAT_00D93A64). (0x638C30 first drops the skeleton's pending job: the
    // job runs here, at once.)
    if (!skeleton_ || !tree_.root) return;
    const f32 dt = time_::TIME_GetDT();
    tree_.preUpdate();
    tree_.weights();
    tree_.goForward(dt, 1);
    tree_.generate();
    // 0x805E4B: with the header's 0x10000, every crossed signal goes to its data (0x835A10): the sounds
    // play on the owner's sound kit, as the EVE animation tracks' do
    if ((flags_ & kSignalCallbacks) && owner()) signalSounds_.dispatch(signals_, *owner());
    // 0x805FD3: with the component's root-motion flags and a nonzero dt, after the signals' part, the
    // root's magic box moves the owner (the ravens' flights, the quest injector's pickup).
    const bool translate = (flags_ & kRootMotionTranslation) != 0;
    const bool rotate = (flags_ & kRootMotionRotation) != 0;
    if (translate && getenv("ZD_DBGMB")) fprintf(stderr, "MB %p %f %f %f dt %f\n", (void*)owner(), tree_.mb().m[12], tree_.mb().m[13], tree_.mb().m[14], dt);
    const bool moveOwnerAfterJob = (translate || rotate) && dt != 0.0f && owner();
    // 0x6E8F70: the job, when there's a leaf and the skeleton has an Edge skeleton; without one
    // the skeleton keeps what it had
    if (tree_.leaves.empty()) {
        if (moveOwnerAfterJob) ownerMagicBoxMove(*owner(), tree_.mb(), translate, rotate);
        return;
    }
    const skl::Skeleton& s = skeleton_->skeleton();
    std::vector<edge::Matrix> locals, owners;
    edge::evaluate(tree_.branches, tree_.leaves, *s.edge(), s.parents(), locals, owners);
    if (locals.size() != s.bones().size()) {
        if (moveOwnerAfterJob) ownerMagicBoxMove(*owner(), tree_.mb(), translate, rotate);
        return;
    }
    std::vector<core::Mat4> l(locals.size()), o(owners.size());
    for (size_t j = 0; j < locals.size(); j++)
        for (int i = 0; i < 16; i++) {
            l[j].m[i] = locals[j][size_t(i)];
            o[j].m[i] = owners[j][size_t(i)];
        }
    skeleton_->poseSet(l, o);
    if (moveOwnerAfterJob) ownerMagicBoxMove(*owner(), tree_.mb(), translate, rotate);
}

}  // namespace act
