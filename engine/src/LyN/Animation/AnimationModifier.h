#pragma once

#include <array>
#include <memory>

#include "EdgeAnimation/AnimationTrackList.h"
#include "BigFile/Archive.h"
#include "Objects/ObjectModifier.h"

namespace LyN::Skeleton {
class Modifier;
}

// The animation component (component class 14, "ViD_ENGTYPE_ANImation", registered at 0x6CA69A;
// .ani, tag ANI, version 4; loader 0x7F5350, object 0x1D0 bytes, vtable 0xCA4680, constructor
// 0x75A6C0; docs/formats/animation.md 3.8): up to three track lists played one after the other on
// the object's skeleton, looping, with no action kit, and the magic box's move applied to the
// object itself when its flags ask for it. The teleporting nurse's ghost runs this way (its
// CINENurse_Z_F_Third.ani: the rush, moving the object), as do a few props and cinematic figures.
namespace LyN::Animation {

constexpr u32 kComponent = 14;

// The track lists one component plays one after the other (+0x2C + 0x20 i).
constexpr size_t kTrackListCount = 3;

class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey, u32 flags,
             std::array<std::shared_ptr<const LyN::EdgeAnimation::AnimationTrackList>, kTrackListCount> trackLists,
             u32 defaultSkeleton);
    Modifier(const Modifier& other) = default;

    // 0x7F5350: the 18-byte modifier header (mu32_Flags +0xC, with 2 and 8 set by 0x6ECC80), the
    // three track lists (+0x2C + 0x20 i), from version 3 three event track lists (+0xA0 + 0x3C i:
    // none in the data, not kept), u32 mu32_DefaultSkl (+0x144). Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 aniKey, u32 objectKey);

    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    // vt+0x1C (0x75AEE0): the base's (0x63EBC0: applied with the flags' bit 0), the skeleton
    // (0x75AFC0), each track list's player from its start (0x7970C0), the current one the first,
    // the last magic box sample (+0x190) and the move (+0x148) the identity
    void enterWorld() override;

    // vt+0x38 (0x75A900 -> 0x75A9E0 -> 0x75AA20), with TIME's dt
    void apply(f32 dt) override;

    u32 flags() const { return flags_; }

private:
    struct Slot {
        std::shared_ptr<const LyN::EdgeAnimation::AnimationTrackList> trackList;  // +0x2C + 0x20 i
        f32 time = 0;                                                             // the player state's +0x14
    };

    // 0x7F56F0(object, move, translate, rotate): the move's translation through the object's
    // 3x3 added to its position, the matrix set (0x62F880)
    void objectMove(const Gear::Mat4& move) const;

    u32 flags_ = 0;  // +0xC
    std::array<Slot, kTrackListCount> slots_;
    u32 defaultSkeleton_ = 0;                      // +0x144, mu32_DefaultSkl
    LyN::Skeleton::Modifier* skeleton_ = nullptr;  // +0x140
    u32 current_ = 0;                              // +0x188
    Gear::Mat4 move_;                              // +0x148: this frame's move
    Gear::Mat4 lastMb_;                            // +0x190: the last magic box sample
};

}  // namespace LyN::Animation
