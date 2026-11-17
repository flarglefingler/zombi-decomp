#include "Sound/SLib/Resources/Set.h"

#include <algorithm>
#include <cmath>

// The sound set resource (.set, SLib type 3) and SLib's random draws:
//   readInsert                 one insert's data, each insert class's Load (vtable + 8)
//   SoundSet::insert, loops    the lookups the player uses
//   parseSet                   the set loader 0x5E9970: version, tagged fields until tag 0, then the file slots
//   inheritSet                 a child set takes what it does not override from its parent (0x5E9040)
//   weightedDraw, multiPlayerPick, startDelayDraw, volumeDraw, pitchDraw
//                              the draws that read the shared random table (this file is built with
//                              -ffp-contract=off: every float sum below keeps the exe's order)
// Was: Set.cpp, RandomDraws.cpp.
// Specified in docs/formats/sound.md.

namespace LyN::Sound {

namespace {

// ---- The set file (loader 0x5E9970) ----

constexpr u32 kOldestSetVersion = 8;                   // the oldest .set version loaded (versions 8..22)
constexpr u32 kNewestSetVersion = 0x16;                // the newest (22)
constexpr u32 kSetVersionWithoutLegacyInserts = 0x16;  // below it the insert type 0x1E is a legacy one, dropped
constexpr u32 kOverrideMaskBits = 32;                  // the override mask (+0x144) holds the tags below 32
constexpr u32 kLow16Mask = 0xFFFF;  // a tag word's low half: the file slot, the aux slot, the type
constexpr u32 kInsertVersionShift = 16;  // the insert's version sits in the high half of its tag word

// The tags (u16), named after the loader's field labels.
constexpr u16 kTagFileDescByIndex = 1;  // u_IndexAndVersionTag + FileDesc
constexpr u16 kTagVolume = 2;  // mi_Volume
constexpr u16 kTagGroup = 4;  // mu_Group
constexpr u16 kTagParent = 5;  // the parent set's key
constexpr u16 kTagFileCount = 6;  // mu_FileCount
constexpr u16 kTagPlayMode = 7;  // me_PlayMode
constexpr u16 kTagLoopBegin = 8;  // mu_FileLoopBegin
constexpr u16 kTagLoopEnd = 9;  // mu_FileLoopEnd
constexpr u16 kTagLoopCount = 10;  // mu_FileLoopCount
constexpr u16 kTagModeFlags = 11;  // mu_ModeFlags
constexpr u16 kTagVolRandomMax = 12;  // mi_VolRandomMax
constexpr u16 kTagVolRandomMin = 13;  // mi_VolRandomMin
constexpr u16 kTagPriorityScale = 14;  // mf_PriorityScale
constexpr u16 kTagPriority = 15;  // ms_Priority
constexpr u16 kTagPlayingMax = 16;  // mu_PlayingMaxCount
constexpr u16 kTagPlayingLimitation = 17;  // me_PlayingLimitation
constexpr u16 kTagInsert = 18;  // one insert (its type and version in the tag word)
constexpr u16 kTagIgnored = 19;  // u_Tag, read and dropped
constexpr u16 kTagAuxSend = 20;  // u_TagSlotAndVersion + an aux send
constexpr u16 kTagAuxSendRemoved = 21;  // u_TagSlotAndVersion: no send on the slot
constexpr u16 kTagFlags = 22;  // us_Flags
constexpr u16 kTagFileDescByFileIndex = 23;  // u_FileIdxAndVersionTag + FileDesc
constexpr u16 kTagCategory = 24;  // mu_CategoryId
constexpr u16 kTagXfade = 25;  // m_xfadeDurationOverloading
constexpr u16 kTagCurveKey = 26;  // the curve at +0x44
constexpr u16 kTagMicroMask = 27;  // mu_MicroMask
constexpr u16 kTagMicroSend = 28;  // mai_MicroSend[id], skipped

constexpr u32 kPlayModeReadAsSorted = 8;  // the play mode 8 is read as 0
constexpr u32 kSetFlagsMask = 0x3F9C;  // us_Flags keeps only these bits

// A legacy insert (type 0x1E, only in sets older than 0x16): the loader drops it, so its data is skipped.
constexpr u16 kLegacyInsertType = 0x1E;
constexpr size_t kLegacyInsertTableBytes = 8 * 4 * 4;  // [I] the fixed table that follows its optional word

// The aux sends (0x5E9E27, the send 0x5F6EA0).
constexpr u32 kAuxSlotBits = 16;  // tag 21 names a slot of the 16 bits at +0x18A
constexpr u32 kAuxLegacyFirstFlag = 2;  // [I] version 0 sends: this flag becomes the new flag 1
constexpr u32 kAuxLegacySecondFlag = 0x20;  // [I] version 0 sends: this flag becomes the new flag 2
constexpr u32 kAuxSendClearedFlag = 4;  // [I] the send flag the loader drops from the file's flags
constexpr u32 kAuxSendVersionNoExtraWords = 2;  // [I] older sends carry one extra word before and after the curve

// ---- The inserts (each class's Load, vtable + 8) ----

// Insert types the loader reads and playback does not use: only their sizes matter.
constexpr u16 kInsertTypeSkipped7 = 7;
constexpr u16 kInsertTypeSkipped25 = 25;
constexpr u16 kInsertTypeSkipped28 = 28;

// The pan insert (0x5FB740): its versions.
constexpr i32 kPanVersionFirst = 0x1000;  // the oldest pan version; older ones throw
constexpr i32 kPanVersionChannelFlags = 0x1001;  // from here the per-channel flags follow
constexpr i32 kPanVersionChannelTable = 0x1002;  // from here a table per channel is skipped (12 words at 0x1002)
constexpr i32 kPanVersionFixedChannels = 0x1004;  // below it the file stores the position count, from it always 8
constexpr i32 kPanVersionSpread = 0x1005;  // from here the four spread values follow
constexpr i32 kPanVersionTableEnd = 0x1006;  // below it (and from 0x1003) a table of 5 words per channel
constexpr u32 kPanChannelCount = 8;  // positions and channel flags kept
constexpr u32 kPanChannelFlagBits = 0xB0000u;  // the insert flag's bits 0x5FB740 rebuilds from the channel flags
constexpr size_t kPanTable1002Words = 12;  // [I] words skipped per channel at version 0x1002
constexpr size_t kPanTableOldWords = 5;  // [I] words skipped per channel below 0x1006

constexpr i32 kVolume3dVersionMask = 2;  // from here the mask word is stored (below it one word is skipped)
constexpr i32 kVolume3dVersionCurves = 3;  // from here a curve key per axis follows

constexpr i32 kFilterVersionOcclusion = 2;  // from here the insert flag and the occlusion frequency follow
constexpr i32 kFilterVersionFrequencies = 4;  // from here the filter parameters block (0x5FE8D0) is stored
constexpr i32 kFilterVersionHighCurve = 5;  // from here the high curve key follows
constexpr i32 kFilterVersionEnd = 6;  // from here the version is unknown (version 0 is too)

constexpr size_t kConeSkippedHeaderBytes = 8;  // [I] two words before the cone's cosines

// The user inserts (0x5E6310): their versions, flag bits and what the loader does with them.
constexpr i32 kUserVersionLatest = 0x1005;  // the newest; every shipped user insert has it
constexpr i32 kUserVersionRateGoal = 0x1000;  // from here the rate and the goal are stored
constexpr i32 kUserVersionChannelTable = 0x1001;  // from here a per-channel table is skipped
constexpr i32 kUserVersionInsertFlag = 0x1003;  // from here mu_InsertFlag is stored
constexpr i32 kUserVersionSmooth = 0x1004;  // from here mf_SmoothFactor is stored
constexpr size_t kUserChannelTableHeaderBytes = 4;  // [I] a word before the table
constexpr size_t kUserChannelTableBytes = 0x200;  // [I] the table of per-channel targets, skipped
constexpr u32 kUserFlagsMigratedMask = 0xF9FFFFFFu;  // [I] the flag bits kept from version 0x1001 on
constexpr u32 kUserSourceDistance = 0x33;  // the source byte of the distance: it always clamps
constexpr u32 kUserKeepButOutOfRange = 0xFF8FFFFFu;  // everything but the wrap, hold and move bits
constexpr u32 kUserOutOfRangeMask = 0xF00000;  // the four out-of-range bits (wrap, hold, move, clamp)

// One insert's data (each class's Load is at its vtable + 8). Unknown types throw: their size
// can't be skipped.
Insert readInsert(LyN::Resource::Reader& reader, const LyN::Resource::Resource& resource, u16 type, u16 version) {
    auto readKey = [&] {
        const size_t at = reader.pos();
        return resource.keyAt(at, reader.readU32());
    };

    Insert insert;
    insert.type = type;
    insert.version = version;
    auto skipU32 = [&](size_t count) { reader.skip(count * 4); };

    switch (type) {
        case Insert::kPitch:  // 0x5FCB10, resource +0xC / +0x10 / +0x14
            insert.pitchRatio = reader.readF32();
            insert.pitchMax = reader.readF32();
            insert.pitchMin = reader.readF32();
            break;

        case Insert::kDoppler:  // 0x5FC450
            insert.dopplerFactor = reader.readF32();
            insert.dopplerMax = reader.readF32();
            if (version) {
                insert.dopplerMin = reader.readF32();
                insert.dopplerVolumeCurve = readKey();
                insert.dopplerCurve = readKey();
            }

            break;

        case Insert::kFadeIn:  // curve key + duration (In_FastExp.crv, 2 s)
        case Insert::kFadeOut:  // (Out_FastExp.crv)
            insert.curveKey = readKey();
            if (version) insert.duration = reader.readF32();
            break;

        case Insert::kPan: {  // 0x5FB740
            if (version < kPanVersionFirst) throw Gear::LoadError(Gear::format("pan insert version %#x", version));
            insert.flags = reader.readU32();
            insert.flags &= ~kPanChannelFlagBits;  // 0x5FB740 rebuilds these from the channel flags.

            // The position count: stored in old files, always 8 from 0x1004.
            const u32 positionCount = version < kPanVersionFixedChannels ? reader.readU32() : kPanChannelCount;
            for (int side = 0; side < 2; side++) {
                for (u32 i = 0; i < positionCount; i++) {
                    const f32 value = reader.readF32();
                    if (i < kPanChannelCount) insert.pan.positions[side][i] = value;
                }

                for (f32& value : insert.pan.bounds[side]) value = reader.readF32();
            }

            for (f32& value : insert.pan.distanceBounds) value = reader.readF32();
            if (version >= kPanVersionChannelFlags) {
                if (version < kPanVersionFixedChannels) skipU32(1);
                for (u32 i = 0; i < positionCount; i++) {
                    const u32 value = reader.readU32();
                    if (i < kPanChannelCount) {
                        insert.pan.channelFlags[i] = value;

                        // 0x5FB740 accumulates these per-channel bits in the insert flag.
                        insert.flags |= value & kPanChannelFlagBits;
                    }
                }

                if (version >= kPanVersionChannelTable) {
                    if (version == kPanVersionChannelTable) {
                        skipU32(size_t(positionCount) * kPanTable1002Words);
                    } else {
                        if (version < kPanVersionTableEnd) skipU32(size_t(positionCount) * kPanTableOldWords);
                        if (version >= kPanVersionSpread)
                            for (f32& value : insert.pan.spread) value = reader.readF32();
                    }
                }
            }

            break;
        }

        case Insert::kVolume3d: {  // 0x5FBEE0
            Volume3d& volume3d = insert.volume3d;
            volume3d.flags = insert.flags = reader.readU32();
            for (auto& axis : volume3d.range) {
                for (f32& distance : axis) distance = reader.readF32();
            }

            volume3d.boxSize = reader.readF32();
            for (f32& value : volume3d.rolloff) value = reader.readF32();
            for (f32& value : volume3d.slope) value = reader.readF32();
            for (f32& value : volume3d.gainMid) value = reader.readF32();
            if (version) {
                if (version < kVolume3dVersionMask) {
                    reader.skip(4);
                } else {
                    volume3d.mask = reader.readU32();
                    if (version >= kVolume3dVersionCurves) {
                        for (u32& curve : volume3d.curves) curve = readKey();  // 0x5FBEE0: a key per axis, 0 for none
                    }
                }
            }

            break;
        }

        case kInsertTypeSkipped7:
        case kInsertTypeSkipped28:
            skipU32(1);
            break;

        case Insert::kFilter:  // filter (0x5FC690): low / high pass with occlusion
            if (version == 0 || version >= kFilterVersionEnd)
                throw Gear::LoadError(Gear::format("filter insert version %u", version));
            if (version < kFilterVersionFrequencies) {
                insert.lowFrequencyCut = reader.readU32();
                if (insert.lowFrequencyCut == 0) insert.lowFrequencyCut = Insert::kDefaultLowFrequencyCut;
            } else {
                const u32 filterVersion = reader.readU32();  // 0x5FE8D0
                if (filterVersion != 0)
                    throw Gear::LoadError(Gear::format("filter parameters version %u", filterVersion));
                for (u32& frequency : insert.filterFrequencies) frequency = reader.readU32();
                insert.lowFrequencyCut = insert.filterFrequencies[1];
            }

            insert.curveKey = readKey();
            if (version >= kFilterVersionOcclusion) {
                insert.insertFlag = reader.readU32();
                insert.occlusionFrequency = reader.readU32();
            }

            if (version >= kFilterVersionHighCurve) insert.highCurveKey = readKey();
            break;

        case kInsertTypeSkipped25:
            skipU32(1);
            if (version) skipU32(2);
            break;

        case Insert::kCone:  // cone / orientation (0x5FC770)
            reader.skip(kConeSkippedHeaderBytes);
            insert.coneInner = reader.readF32();
            insert.coneOuter = reader.readF32();
            insert.coneVolumeCurve = readKey();
            insert.coneFilterCurve = readKey();
            for (f32& component : insert.coneOrientation) component = reader.readF32();  // mt_Orientation
            skipU32(1);  // mask (u16 + u16 before version 2)

            break;

        case Insert::kMicAngle:  // 0xC8D990: no data (its curves are the micros', micro_config.h)
            break;

        case Insert::kSignal:  // 0x5FCBC0: the signal tracks' mask (+0xC), then the signal's id (+0x10)
            insert.signalTracks = reader.readU32();
            insert.signalId = reader.readU32();
            break;

        default:
            if (type >= Insert::kFirstUserType && type < Insert::kEndUserType) {
                // user insert (0x5E6310): a game parameter through a curve
                if (version > kUserVersionLatest)
                    throw Gear::LoadError(Gear::format("user insert version %#x", version));
                insert.flags = reader.readU32();
                insert.curveKey = readKey();
                if (version >= kUserVersionRateGoal) {
                    insert.rate = reader.readF32();  // +0x14
                    insert.goal = reader.readF32();  // +0x18
                }

                if (version >= kUserVersionChannelTable) {
                    reader.skip(kUserChannelTableHeaderBytes + kUserChannelTableBytes);
                    insert.flags &= kUserFlagsMigratedMask;
                }

                // Version 0x1001 converted older per-channel targets into mu_InsertFlag bits (and
                // a per-channel pitch into a per-channel volume); every shipped user insert is
                // 0x1005, so that branch isn't reproduced.
                if (version >= kUserVersionInsertFlag) {
                    insert.insertFlag = reader.readU32();  // mu_InsertFlag

                    // Distance (0x33) always clamps; otherwise clamping is the default when no
                    // out-of-range behaviour is set.
                    if ((insert.flags & Insert::kUserByteMask) == kUserSourceDistance)
                        insert.flags = (insert.flags & kUserKeepButOutOfRange) | Insert::kUserClamp;
                    else if (!(insert.flags & kUserOutOfRangeMask))
                        insert.flags |= Insert::kUserClamp;
                }

                if (version >= kUserVersionSmooth) insert.smooth = reader.readF32();  // mf_SmoothFactor
                break;
            }

            throw Gear::LoadError(Gear::format("unknown insert type %u", type));
    }

    return insert;
}

}  // namespace

const Insert* SoundSet::insert(u16 type) const {
    for (const Insert& candidate : inserts) {
        if (candidate.type == type) return &candidate;
    }

    return nullptr;
}

bool SoundSet::loops() const {
    return std::any_of(fileDescs.begin(), fileDescs.end(), [](const FileDesc& file) { return file.loop(); });
}

SoundSet parseSet(const LyN::Resource::Resource& resource) {
    resource.expectTag("SET_");
    LyN::Resource::Reader reader(resource.data());
    SoundSet set;
    set.version = reader.readU32();
    if (set.version < kOldestSetVersion || set.version > kNewestSetVersion)
        throw Gear::LoadError(Gear::format("set version %u not supported", set.version));

    auto fileDesc = [&](u32 slot) -> FileDesc& {
        if (slot >= set.fileDescs.size()) set.fileDescs.resize(slot + 1);
        return set.fileDescs[slot];
    };

    for (;;) {
        const u16 tag = reader.readU16();
        if (tag == 0) break;
        if (tag < kOverrideMaskBits) set.overrideMask |= 1u << tag;
        switch (tag) {
            case kTagFileDescByIndex:  // u_IndexAndVersionTag + FileDesc
            case kTagFileDescByFileIndex: {  // u_FileIdxAndVersionTag + FileDesc
                FileDesc& file = fileDesc(reader.readU32() & kLow16Mask);
                file.blankDuration = reader.readF32();
                file.chance = reader.readF32();
                file.delay = reader.readF32();
                file.deltaDelay = reader.readF32();
                file.volume = reader.readF32();
                file.flags = reader.readU32();

                break;
            }

            case kTagVolume:
                set.volume = Millibel(reader.readU32());
                break;

            case kTagGroup:
                set.group = reader.readU32();
                break;

            case kTagParent: {
                const size_t at = reader.pos();
                set.parentKey = resource.keyAt(at, reader.readU32());
                break;
            }

            case kTagFileCount:
                set.fileCount = reader.readU32();

                break;

            case kTagPlayMode:
                set.playMode = reader.readU32();
                if (set.playMode == kPlayModeReadAsSorted) set.playMode = 0;
                break;

            case kTagLoopBegin:
                set.loopBegin = reader.readU32();
                break;

            case kTagLoopEnd:
                set.loopEnd = reader.readU32();
                break;

            case kTagLoopCount:
                set.loopCount = i32(reader.readU32());

                break;

            case kTagModeFlags:
                set.modeFlags = reader.readU32();
                break;

            case kTagVolRandomMax:
                set.volRandomMax = Millibel(reader.readU32());
                break;

            case kTagVolRandomMin:
                set.volRandomMin = Millibel(reader.readU32());
                break;

            case kTagPriorityScale:
                set.priorityScale = reader.readF32();
                break;

            case kTagPriority:
                set.priority = reader.readU16();

                break;

            case kTagPlayingMax:
                set.playingMax = reader.readU16();
                break;

            case kTagPlayingLimitation:
                set.playingLimitation = reader.readU32();
                break;

            case kTagInsert: {
                const u32 typeAndVersion = reader.readU32();
                const u16 type = u16(typeAndVersion & kLow16Mask);
                const u16 version = u16(typeAndVersion >> kInsertVersionShift);

                if (set.version < kSetVersionWithoutLegacyInserts && type == kLegacyInsertType) {
                    // legacy insert, dropped by the loader
                    if (reader.readU32() & 1) reader.skip(4);
                    reader.skip(kLegacyInsertTableBytes);
                    break;
                }

                set.inserts.push_back(readInsert(reader, resource, type, version));
                break;
            }

            case kTagIgnored:
                reader.skip(4);
                break;  // u_Tag

            case kTagAuxSend: {  // aux send (reverb / echo), 0x5E9E27
                // u_TagSlotAndVersion: the slot in the low 16 bits (the version above: below 1 the
                // set's flag 0x40), then the send (0x5F6EA0): version, flags, level, curve
                const u32 slot = reader.readU32() & kLow16Mask;
                const u32 version = reader.readU32();
                u32 flags = reader.readU32();

                if (version == 0)
                    flags = u32(flags & kAuxLegacyFirstFlag ? 1 : 0) | u32(flags & kAuxLegacySecondFlag ? 2 : 0);
                const Millibel level = Millibel(reader.readU32());
                if (version < kAuxSendVersionNoExtraWords) reader.skip(4);
                const size_t curveAt = reader.pos();
                const u32 curve = resource.keyAt(curveAt, reader.readU32());
                if (version < kAuxSendVersionNoExtraWords) reader.skip(4);
                if (slot < set.auxSends.size()) {
                    set.auxSends[slot] = {true, flags & ~kAuxSendClearedFlag, level, curve};
                    set.auxSendsOwn |= u16(1u << slot);  // +0x188
                }

                break;
            }

            // u_TagSlotAndVersion: no send on the slot, the parent's neither (0x5E9EA4: +0x18A)
            case kTagAuxSendRemoved: {
                const u32 slot = reader.readU32() & kLow16Mask;
                if (slot < kAuxSlotBits) set.auxSendsRemoved |= u16(1u << slot);
                break;
            }

            case kTagFlags:
                set.flags = reader.readU16() & kSetFlagsMask;
                break;

            case kTagCategory:
                set.category = reader.readU32();
                break;

            case kTagXfade:
                set.xfade = reader.readU32();

                break;

            case kTagCurveKey:
                set.curveKey = reader.readU32();
                break;

            case kTagMicroMask:
                set.microMask = reader.readU32();
                break;

            case kTagMicroSend:
                reader.skip(8);
                break;  // mai_MicroSend[id]

            default:
                throw Gear::LoadError(Gear::format("unknown set tag %u at %#zx", tag, reader.pos() - 2));
        }
    }

    // Files come from the reference table, not the tag stream (0x5E9560): every reference
    // the loader resolves whose role (its SLib type) isn't 3 is the next file slot.
    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (!ref.resolvedByLoader() || ref.role == 3) continue;
        set.files.push_back(ref.key);
        set.fileTypes.push_back(ref.role);
    }

    if (set.fileDescs.size() < set.fileCount) set.fileDescs.resize(set.fileCount);
    return set;
}

void inheritSet(SoundSet& child, const SoundSet& parent) {
    const u32 missing = ~child.overrideMask;
    auto inherits = [&](u32 tag) { return (missing >> tag) & 1; };

    if (inherits(kTagFlags)) child.flags = parent.flags;
    if (inherits(kTagPlayMode)) child.playMode = parent.playMode;
    if (inherits(kTagLoopBegin)) child.loopBegin = parent.loopBegin;
    if (inherits(kTagLoopEnd)) child.loopEnd = parent.loopEnd;
    if (inherits(kTagLoopCount)) child.loopCount = parent.loopCount;
    if (inherits(kTagModeFlags)) child.modeFlags = parent.modeFlags;
    if (inherits(kTagVolume)) child.volume = parent.volume;
    if (inherits(kTagVolRandomMax)) child.volRandomMax = parent.volRandomMax;
    if (inherits(kTagVolRandomMin)) child.volRandomMin = parent.volRandomMin;
    if (inherits(kTagPriorityScale)) child.priorityScale = parent.priorityScale;
    if (inherits(kTagPriority)) child.priority = parent.priority;
    if (inherits(kTagPlayingMax)) child.playingMax = parent.playingMax;
    if (inherits(kTagPlayingLimitation)) child.playingLimitation = parent.playingLimitation;
    if (inherits(kTagGroup)) child.group = parent.group;
    if (inherits(kTagMicroMask)) child.microMask = parent.microMask;
    if (inherits(kTagCategory)) child.category = parent.category;
    if (inherits(kTagXfade)) child.xfade = parent.xfade;
    if (inherits(kTagCurveKey)) child.curveKey = parent.curveKey;
    for (const Insert& insert : parent.inserts) {
        if (!child.insert(insert.type)) child.inserts.push_back(insert);
    }

    // The aux sends (+0xD4..+0xE0): a slot without the child's own send takes the parent's copy
    // unless tag 21 removed it, which leaves none (0x5E9040: 0x5E1130 / 0x5E1050)
    for (size_t slot = 0; slot < child.auxSends.size(); slot++) {
        const u16 bit = u16(1u << slot);
        if (child.auxSendsOwn & bit) continue;
        child.auxSends[slot] = (child.auxSendsRemoved & bit) ? SoundSet::AuxSend{} : parent.auxSends[slot];
    }
}

namespace {

// ---- SLib's random draws ----

constexpr f32 kMinimumSum = 0.1f;  // DAT_00D25090
constexpr f32 kHalf = 0.5f;  // DAT_00D2509C
constexpr f32 kPitchSeparation = 0.03f;  // DAT_00C8DA0C

// 0x5CA5E0's partial sums: eight at a time while at least eight weights are left, then groups of four
constexpr u32 kWideGroupSize = 8;
constexpr u32 kNarrowGroupSize = 4;
constexpr u32 kNarrowGroupShift = 2;  // log2 of kNarrowGroupSize: the exe counts the groups with a shift

// The weight at an index, 0 past the end of the weights (the exe reads the heap there)
f32 weightAt(const std::vector<f32>& weights, u32 index) { return index < weights.size() ? weights[index] : 0.0f; }

// 0x5CA5E0's sum over [from, to)
f32 weightSum(const std::vector<f32>& weights, u32 from, u32 to) {
    f32 sum = 0.0f;
    if (from >= to) return sum;
    u32 at = from;
    if (to - from >= kWideGroupSize) {
        f32 partial0 = 0, partial1 = 0, partial2 = 0, partial3 = 0, partial4 = 0, partial5 = 0, partial6 = 0,
            partial7 = 0;
        const u32 stop = to - ((to - from) & (kWideGroupSize - 1));

        do {
            partial0 += weightAt(weights, at);
            partial1 += weightAt(weights, at + 1);
            partial2 += weightAt(weights, at + 2);
            partial3 += weightAt(weights, at + 3);
            partial4 += weightAt(weights, at + 4);
            partial5 += weightAt(weights, at + 5);
            partial6 += weightAt(weights, at + 6);
            partial7 += weightAt(weights, at + 7);
            at += kWideGroupSize;
        } while (at < stop);
        sum = partial6 + partial2 + partial4 + partial0 + partial7 + partial3 + partial5 + partial1;
    }

    if (at < to) {
        if (to - at >= kNarrowGroupSize) {
            u32 groups = ((to - at - kNarrowGroupSize) >> kNarrowGroupShift) + 1;
            while (groups--) {
                sum = sum + weightAt(weights, at) + weightAt(weights, at + 1) + weightAt(weights, at + 2) +
                      weightAt(weights, at + 3);
                at += kNarrowGroupSize;
            }
        }

        for (; at < to; at++) sum += weightAt(weights, at);
    }

    return sum;
}

}  // namespace

i32 weightedDraw(const std::vector<f32>& weights, u32 from, u32 to, Gear::RandomTable& table) {
    const f32 sum = weightSum(weights, from, to);
    if (!(kMinimumSum < std::fabs(sum))) return -1;

    const f32 draw = table.next();
    f32 cumulative = weightAt(weights, from);
    u32 slot = from;
    while (slot + 1 <= to) {
        if (draw * sum < cumulative) return i32(slot);
        slot++;
        cumulative += weightAt(weights, slot);
    }

    if (draw * sum < cumulative) return i32(to) - 1;
    return -1;
}

i32 multiPlayerPick(const std::vector<u16>& cumulative, Gear::RandomTable& table) {
    if (cumulative.empty() || cumulative.back() == 0) return 0;

    f32 value = f32(u32(cumulative.back()) + 1) * table.next();
    value = value <= 0.0f ? value - kHalf : value + kHalf;
    const i32 wanted = i32(value);
    for (size_t i = 0; i < cumulative.size(); i++) {
        if (wanted <= i32(cumulative[i])) return i32(i);
    }

    return 0;
}

f32 startDelayDraw(const FileDesc& file, Gear::RandomTable& table) {
    const f32 negated = -file.deltaDelay;
    const f32 value = (file.deltaDelay - negated) * table.next() + negated + file.delay;
    return value < 0.0f ? 0.0f : value;
}

i32 volumeDraw(const SoundSet& set, Gear::RandomTable& table) {
    const f32 value = (f32(set.volRandomMax + 1) - f32(set.volRandomMin)) * table.next() + f32(set.volRandomMin);
    return set.volume + (value <= 0.0f ? i32(value - kHalf) : i32(value + kHalf));
}

f32 pitchDraw(const Insert& pitch, f32 last, Gear::RandomTable& table) {
    const f32 span = pitch.pitchMax - pitch.pitchMin;
    const f32 half = span * kHalf;
    const f32 separation = half <= kPitchSeparation ? half : kPitchSeparation;
    f32 value = span * table.next() + pitch.pitchMin;

    if (std::fabs(last - value) <= separation) {
        value = span * table.next() + pitch.pitchMin;
        if (std::fabs(last - value) <= separation) {
            value = last + separation;
            if (pitch.pitchMax <= value && value != pitch.pitchMax) value = last - separation;
        }
    }

    return value;
}

}  // namespace LyN::Sound
