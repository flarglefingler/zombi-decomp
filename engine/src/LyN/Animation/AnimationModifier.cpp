#include "Animation/AnimationModifier.h"

#include <vector>

#include "Actions/Action.h"
#include "Gear/Logging/Log.h"
#include "EdgeAnimation/AnimationTrackList.h"
#include "Math/matrix.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Time/Time.h"

namespace LyN::Animation {

Modifier::Modifier(u32 fileKey, u32 objectKey, u32 flags,
                   std::array<std::shared_ptr<const LyN::EdgeAnimation::AnimationTrackList>, 3> anims,
                   u32 defaultSkeleton)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), flags_(flags), defaultSkeleton_(defaultSkeleton) {
    for (size_t i = 0; i < 3; i++) slots_[i].trl = std::move(anims[i]);
}

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 aniKey, u32 objectKey) {
    auto bytes = library.read(aniKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", aniKey));
    const LyN::Resource::Resource ani(std::move(*bytes));
    ani.expectTag("ANI");

    // 0x7F5350
    const LyN::Objects::ModifierHeader header = LyN::Objects::readModifierHeader(ani);
    LyN::Resource::Reader r(ani.data());
    r.skip(18);
    std::array<std::shared_ptr<const LyN::EdgeAnimation::AnimationTrackList>, 3> anims;
    for (auto& a : anims) {
        const u32 key = r.readU32();
        if (!key) continue;
        auto trl = library.read(key);
        if (!trl) throw Gear::LoadError(Gear::format("%08X: its track list %08X isn't in the archives", aniKey, key));
        a = std::make_shared<const LyN::EdgeAnimation::AnimationTrackList>(
            LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*trl))));
    }

    // The event track lists (0x75ADE0's players, 0x7706F0): [I] none in the data, not read
    if (ani.version() >= 3) r.skip(12);
    const u32 defaultSkeleton = r.readU32();

    // 0x6ECC80 sets 2 and 8 (applied and rendered) after reading mu32_Flags; the init derives them
    // again from bits 0 and 2 (0x63EBC0)
    return std::make_unique<Modifier>(aniKey, objectKey, header.flags | 2 | 8, std::move(anims), defaultSkeleton);
}

void Modifier::enterWorld() {
    // 0x75AEE0. 0x63EBC0: applied with bit 0 (the shipped files: the ghost's 0x10025 and five
    // props' 0x5 start playing, the eleven 0x4 wait for a script to apply them)
    appliedSet((flags_ & 1) != 0);

    // 0x75AFC0: the object's skeleton modifier of ID mu32_DefaultSkl (0x6339A0), when it has an
    // Edge skeleton (+0x2C)
    skeleton_ = owner() ? static_cast<LyN::Skeleton::Modifier*>(
                              owner()->modifierById(LyN::Skeleton::kComponent, i32(defaultSkeleton_)))
                        : nullptr;
    if (skeleton_ && !skeleton_->skeleton().edge()) skeleton_ = nullptr;
    lastMb_ = Gear::Mat4{};  // +0x190 (DAT_00DB9218)
    for (Slot& s : slots_) s.time = 0.0f;  // 0x75B020 -> 0x7970C0
    current_ = 0;                          // +0x188 (and the events' +0x18C)
    move_ = Gear::Mat4{};                  // +0x148
}

void Modifier::apply(f32) {
#pragma clang fp contract(off)
    // 0x75A900 (the skeleton's pending job dropped, 0x638C30: none here), then 0x75AA20 with
    // TIME's dt (DAT_00D93A64); the events' part (0x75ADE0) has nothing to play
    const f32 dt = LyN::Time::TIME_GetDT();
    if (!skeleton_ || !slots_[current_].trl) return;
    const LyN::Skeleton::Skeleton& skel = skeleton_->skeleton();
    move_ = Gear::Mat4{};  // +0x148
    f32 left = dt;
    bool done = false;
    while (!done) {
        Slot& s = slots_[current_];
        const LyN::EdgeAnimation::AnimationTrackList& trl = *s.trl;

        // The player (DAT_00DAC90C, 0x6E92F0 -> 0x6E3940 with flags 1: no signals): its time on by
        // what's left, clamped to the duration; what's past the end comes back
        if (left != 0.0f) {
            s.time = s.time + left;
            f32 past = 0.0f;
            if (trl.duration() < s.time) {
                past = s.time - trl.duration();
                s.time = trl.duration();
            }

            left = past;
        }

        // 0x6E9410 -> 0x6E3AA0 on the skeleton: past the end, the magic box alone (0x6E2C40, the
        // skeleton's joint 0); else the whole pose (0x6E2B90: a job of one leaf, run by 0x638D90)
        Gear::Mat4 mb;
        if (trl.hasAnimation()) {
            if (0.0f < left) {
                mb = LyN::Actions::magicBoxSample(trl.animation(), *skel.edge(), s.time, 0);
            } else {
                const LyN::EdgeAnimation::Leaf leaf{&trl.animation(), trl.animation().headerSize(), 0, s.time};
                std::vector<LyN::EdgeAnimation::Matrix> locals, owners;
                LyN::EdgeAnimation::evaluate({}, std::span<const LyN::EdgeAnimation::Leaf>(&leaf, 1), *skel.edge(),
                                             skel.parents(), locals, owners);
                if (locals.size() == skel.bones().size() && !locals.empty()) {
                    std::vector<Gear::Mat4> l(locals.size()), o(owners.size());
                    for (size_t j = 0; j < locals.size(); j++)
                        for (int i = 0; i < 16; i++) {
                            l[j].m[i] = locals[j][size_t(i)];
                            o[j].m[i] = owners[j][size_t(i)];
                        }
                    skeleton_->poseSet(l, o);
                    mb = l[0];
                }
            }
        }

        // The move since the last sample: the new sample (+0x190) times the last one's inverse
        // (0x4B0A90, 0x4B0EE0), added to this frame's (0x4B0D20 on the 3x3, the translations summed)
        const Gear::Mat4 inverse = LyN::Math::invertAffine(lastMb_);
        lastMb_ = mb;
        const Gear::Mat4 delta = LyN::Math::mul(lastMb_, inverse);
        LyN::Actions::magicBoxCompose(move_, delta);
        done = left <= 1e-7f;  // DAT_00CA4674
        if (!done) {
            // The next track list (wrapping, the empty slots skipped) from its start
            lastMb_ = Gear::Mat4{};
            current_++;
            while (current_ < 3 && !slots_[current_].trl) current_++;
            if (current_ == 3) {
                current_ = 0;
                while (current_ < 3 && !slots_[current_].trl) current_++;
            }

            slots_[current_].time = 0.0f;
        }
    }

    // The flags 0x30000 (0x10000 the translation, 0x20000 the rotation), with a dt: the object moved
    if ((flags_ & 0x30000) != 0 && dt != 0.0f) objectMove(move_);
}

void Modifier::objectMove(const Gear::Mat4& move) const {
#pragma clang fp contract(off)
    // 0x7F56F0. [I] The rotation (0x20000: the move's 3x3 into the block's second matrix) isn't
    // mirrored: no shipped .ani has it
    LyN::Objects::GameObject* o = owner();
    if (!o || (flags_ & 0x10000) == 0) return;
    Gear::Mat4 m;
    o->matrixGetM44(&m);

    // 0x479230: the move's translation through the object's axes; 0x498AD0: added to its position
    const f32 tx = move.m[12], ty = move.m[13], tz = move.m[14];
    const f32 dx = (m.m[4] * ty + tx * m.m[0]) + m.m[8] * tz;
    const f32 dy = (m.m[1] * tx + m.m[5] * ty) + m.m[9] * tz;
    const f32 dz = (m.m[2] * tx + m.m[6] * ty) + m.m[10] * tz;

    m.m[12] = dx + m.m[12];
    m.m[13] = m.m[13] + dy;
    m.m[14] = m.m[14] + dz;
    o->matrixSetM44(&m);  // 0x62F880(block, 1, 1)
}

}  // namespace LyN::Animation
