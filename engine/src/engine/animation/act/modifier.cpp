#include "act/modifier.h"

#include <algorithm>

#include "core/log.h"
#include "edge/blend.h"
#include "obj/game_object.h"
#include "obj/modifier_header.h"
#include "skl/modifier.h"
#include "time/time.h"

namespace act {

Modifier::Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const Kit> kit, u32 defaultSkeleton, u32 flags)
    : obj::Modifier(kComponent, fileKey, objectKey), kit_(std::move(kit)), defaultSkeleton_(defaultSkeleton),
      flags_(flags) {
    tree_.table = &table_;
    tree_.signals = &signals_;
    // A model never enters the world (the kits' template objects, docs/deviations.md T42 (1)), yet
    // the exe's object has run its component's init: its table holds its kit's actions (0x75B9C0),
    // which is what ACT_KitMerge reads from a source (the first-person fixed part's unarmed kit).
    tableFromKit();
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
    if (!kit_) return;

    for (u32 i = 0; i < kActionSlots; i++) table_.actions[i] = kit_->action(i);
}

void Modifier::merge(const Modifier& source, u32 flags, u32 from, u32 to) {
    // 0x8062D0
    for (u32 i = from; i <= to && i < kActionSlots; i++) {
        if (((flags & 1) == 0 || table_.actions[i] == nullptr) && ((flags & 2) == 0 || source.table_.actions[i] != nullptr))
            table_.actions[i] = source.table_.actions[i];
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
    // With the header's 0x20000, the tree's own action node at its root as the current one
    // (0x6E8C10(2, 0)): the actions ACT_CurSet plays (the player camera's custom camera,
    // GPE_Camera.aci; the pickups', the rats', the cinematics'). (With 2 as well it would play
    // action 0 at once, 0x77BE50(0, 0): no kit in the data has both.)
    if (flags_ & 0x20000) currentNode = tree_.nodeAdd(Node::kAction, nullptr);
}

void Modifier::apply(f32) {
    // 0x805DE0, with TIME's dt (DAT_00D93A64). (0x638C30 first drops the skeleton's pending job: the
    // job runs here, at once.)
    if (!skeleton_ || !tree_.root) return;
    const f32 dt = time_::TIME_GetDT();
    tree_.preUpdate();
    tree_.weights();
    tree_.goForward(dt, 1);
    tree_.generate();
    // 0x6E8F70: the job, when there's a leaf and the skeleton has an Edge skeleton; without one
    // the skeleton keeps what it had
    if (tree_.leaves.empty()) return;
    const skl::Skeleton& s = skeleton_->skeleton();
    std::vector<edge::Matrix> locals, owners;
    edge::evaluate(tree_.branches, tree_.leaves, *s.edge(), s.parents(), locals, owners);
    if (locals.size() != s.bones().size()) return;
    std::vector<core::Mat4> l(locals.size()), o(owners.size());
    for (size_t j = 0; j < locals.size(); j++)
        for (int i = 0; i < 16; i++) {
            l[j].m[i] = locals[j][size_t(i)];
            o[j].m[i] = owners[j][size_t(i)];
        }
    skeleton_->poseSet(l, o);
}

}  // namespace act
