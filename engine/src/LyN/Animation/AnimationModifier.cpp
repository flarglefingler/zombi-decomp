#include "Animation/AnimationModifier.h"

#include <vector>

#include "Actions/Action.h"
#include "Gear/Logging/Log.h"
#include "EdgeAnimation/AnimationTrackList.h"
#include "Math/Matrices.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Time/Time.h"

namespace LyN::Animation {

namespace {

// The .ani file (loader 0x7F5350): the modifier header takes 18 bytes; from version 3 on, three event track list
// keys (3 * 4 bytes) follow the track lists.
constexpr size_t kModifierHeaderSize = 18;
constexpr u32 kEventTrackListsVersion = 3;
constexpr size_t kEventTrackListKeysSize = 12;

// The modifier's flags (mu32_Flags, +0xC). Bit 0 starts the track lists playing when the object enters the world
// (0x63EBC0); 2 and 8 (applied and rendered) are set after the read (0x6ECC80); 0x10000 moves the object by the
// magic box's translation, 0x20000 by its rotation (0x7F56F0: only the translation is mirrored).
constexpr u32 kFlagStartApplied = 1;
constexpr u32 kFlagApplied = 2;
constexpr u32 kFlagRendered = 8;
constexpr u32 kFlagMoveTranslation = 0x10000;
constexpr u32 kFlagMoveRotation = 0x20000;
constexpr u32 kFlagsMoveObject = kFlagMoveTranslation | kFlagMoveRotation;  // 0x30000

// The matrix of 16 floats the poses are copied through.
constexpr int kMatrixElementCount = 16;

}  // namespace

Modifier::Modifier(
    u32 fileKey, u32 objectKey, u32 flags,
    std::array<std::shared_ptr<const LyN::EdgeAnimation::AnimationTrackList>, kTrackListCount> trackLists,
    u32 defaultSkeleton)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), flags_(flags), defaultSkeleton_(defaultSkeleton) {
    for (size_t i = 0; i < kTrackListCount; i++) slots_[i].trackList = std::move(trackLists[i]);
}

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 aniKey, u32 objectKey) {
    auto bytes = library.read(aniKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", aniKey));

    const LyN::Resource::Resource ani(std::move(*bytes));
    ani.expectTag("ANI");

    // 0x7F5350
    const LyN::Objects::ModifierHeader header = LyN::Objects::readModifierHeader(ani);
    LyN::Resource::Reader reader(ani.data());
    reader.skip(kModifierHeaderSize);

    std::array<std::shared_ptr<const LyN::EdgeAnimation::AnimationTrackList>, kTrackListCount> trackLists;
    for (auto& trackList : trackLists) {
        const u32 key = reader.readU32();
        if (!key) continue;

        auto trackListBytes = library.read(key);
        if (!trackListBytes)
            throw Gear::LoadError(Gear::format("%08X: its track list %08X isn't in the archives", aniKey, key));

        trackList = std::make_shared<const LyN::EdgeAnimation::AnimationTrackList>(
            LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*trackListBytes))));
    }

    // The event track lists (0x75ADE0's players, 0x7706F0): [I] none in the data, not read
    if (ani.version() >= kEventTrackListsVersion) reader.skip(kEventTrackListKeysSize);

    const u32 defaultSkeleton = reader.readU32();

    // 0x6ECC80 sets 2 and 8 (applied and rendered) after reading mu32_Flags; the init derives them
    // again from bits 0 and 2 (0x63EBC0)
    return std::make_unique<Modifier>(aniKey, objectKey, header.flags | kFlagApplied | kFlagRendered,
                                      std::move(trackLists), defaultSkeleton);
}

void Modifier::enterWorld() {
    // 0x75AEE0. 0x63EBC0: applied with bit 0 (the shipped files: the ghost's 0x10025 and five
    // props' 0x5 start playing, the eleven 0x4 wait for a script to apply them)
    appliedSet((flags_ & kFlagStartApplied) != 0);

    // 0x75AFC0: the object's skeleton modifier of ID mu32_DefaultSkl (0x6339A0), when it has an
    // Edge skeleton (+0x2C)
    skeleton_ = owner() ? static_cast<LyN::Skeleton::Modifier*>(
                              owner()->modifierById(LyN::Skeleton::kComponent, i32(defaultSkeleton_)))
                        : nullptr;
    if (skeleton_ && !skeleton_->skeleton().edge()) skeleton_ = nullptr;

    lastMb_ = Gear::Mat4{};  // +0x190 (DAT_00DB9218)
    for (Slot& slot : slots_) slot.time = 0.0f;  // 0x75B020 -> 0x7970C0
    current_ = 0;                                // +0x188 (and the events' +0x18C)
    move_ = Gear::Mat4{};                        // +0x148
}

// A function that calls header inline math (Math::mul, invertAffine) in a unit built with -ffp-contract=off:
// kept whole, not cut into steps (the linker would keep another copy of the inline function).
void Modifier::apply(f32) {
#pragma clang fp contract(off)
    // 0x75A900 (the skeleton's pending job dropped, 0x638C30: none here), then 0x75AA20 with
    // TIME's dt (DAT_00D93A64); the events' part (0x75ADE0) has nothing to play
    const f32 dt = LyN::Time::TIME_GetDT();
    if (!skeleton_ || !slots_[current_].trackList) return;

    const LyN::Skeleton::Skeleton& skeleton = skeleton_->skeleton();
    move_ = Gear::Mat4{};  // +0x148

    f32 left = dt;
    bool done = false;
    while (!done) {
        Slot& slot = slots_[current_];
        const LyN::EdgeAnimation::AnimationTrackList& trackList = *slot.trackList;

        // The player (DAT_00DAC90C, 0x6E92F0 -> 0x6E3940 with flags 1: no signals): its time on by
        // what's left, clamped to the duration; what's past the end comes back
        if (left != 0.0f) {
            slot.time = slot.time + left;
            f32 past = 0.0f;
            if (trackList.duration() < slot.time) {
                past = slot.time - trackList.duration();
                slot.time = trackList.duration();
            }

            left = past;
        }

        // 0x6E9410 -> 0x6E3AA0 on the skeleton: past the end, the magic box alone (0x6E2C40, the
        // skeleton's joint 0); else the whole pose (0x6E2B90: a job of one leaf, run by 0x638D90)
        Gear::Mat4 sample;
        if (trackList.hasAnimation()) {
            if (0.0f < left) {
                sample = LyN::Actions::magicBoxSample(trackList.animation(), *skeleton.edge(), slot.time, 0);
            } else {
                const LyN::EdgeAnimation::Leaf leaf{&trackList.animation(), trackList.animation().headerSize(), 0,
                                                    slot.time};
                std::vector<LyN::EdgeAnimation::Matrix> locals, owners;

                LyN::EdgeAnimation::evaluate({}, std::span<const LyN::EdgeAnimation::Leaf>(&leaf, 1), *skeleton.edge(),
                                             skeleton.parents(), locals, owners);

                if (locals.size() == skeleton.bones().size() && !locals.empty()) {
                    std::vector<Gear::Mat4> localPose(locals.size()), ownerPose(owners.size());
                    for (size_t bone = 0; bone < locals.size(); bone++) {
                        for (int element = 0; element < kMatrixElementCount; element++) {
                            localPose[bone].m[element] = locals[bone][size_t(element)];
                            ownerPose[bone].m[element] = owners[bone][size_t(element)];
                        }
                    }

                    skeleton_->poseSet(localPose, ownerPose);
                    sample = localPose[0];
                }
            }
        }

        // The move since the last sample: the new sample (+0x190) times the last one's inverse
        // (0x4B0A90, 0x4B0EE0), added to this frame's (0x4B0D20 on the 3x3, the translations summed)
        const Gear::Mat4 inverse = LyN::Math::invertAffine(lastMb_);
        lastMb_ = sample;
        const Gear::Mat4 delta = LyN::Math::mul(lastMb_, inverse);
        LyN::Actions::magicBoxCompose(move_, delta);

        done = left <= 1e-7f;  // DAT_00CA4674
        if (!done) {
            // The next track list (wrapping, the empty slots skipped) from its start
            lastMb_ = Gear::Mat4{};
            current_++;
            while (current_ < kTrackListCount && !slots_[current_].trackList) current_++;

            if (current_ == kTrackListCount) {
                current_ = 0;
                while (current_ < kTrackListCount && !slots_[current_].trackList) current_++;
            }

            slots_[current_].time = 0.0f;
        }
    }

    // The flags 0x30000 (0x10000 the translation, 0x20000 the rotation), with a dt: the object moved
    if ((flags_ & kFlagsMoveObject) != 0 && dt != 0.0f) objectMove(move_);
}

void Modifier::objectMove(const Gear::Mat4& move) const {
#pragma clang fp contract(off)
    // 0x7F56F0. [I] The rotation (0x20000: the move's 3x3 into the block's second matrix) isn't
    // mirrored: no shipped .ani has it
    LyN::Objects::GameObject* object = owner();
    if (!object || (flags_ & kFlagMoveTranslation) == 0) return;

    Gear::Mat4 matrix;
    object->matrixGetM44(&matrix);

    // 0x479230: the move's translation through the object's axes; 0x498AD0: added to its position
    const f32 tx = move.m[12], ty = move.m[13], tz = move.m[14];
    const f32 dx = (matrix.m[4] * ty + tx * matrix.m[0]) + matrix.m[8] * tz;
    const f32 dy = (matrix.m[1] * tx + matrix.m[5] * ty) + matrix.m[9] * tz;
    const f32 dz = (matrix.m[2] * tx + matrix.m[6] * ty) + matrix.m[10] * tz;

    matrix.m[12] = dx + matrix.m[12];
    matrix.m[13] = matrix.m[13] + dy;
    matrix.m[14] = matrix.m[14] + dz;
    object->matrixSetM44(&matrix);  // 0x62F880(block, 1, 1)
}

}  // namespace LyN::Animation
