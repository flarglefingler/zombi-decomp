// TrackList (source): reads an object's event track list (.tre, tag TRE_, and the CINA camera lists that share
// its layout) into plain structs. One sequential walk over the tracks (trackHeaders, mirroring 0x70C200) finds where
// every track and cue lies; the readers on top of it pick what the engine needs from that map:
//   - parseEventTimeline: every track and cue boundary of the list;
//   - parseEventVideoTracks, parseEventSoundTracks, parseEventScriptTracks: the typed views of type 24 (Bink),
//     type 10 (sound) and type 1 (AI script) tracks;
//   - eventCameraValue: one decoded type-12 camera order;
//   - parseEventSpin: the spinning light of a list whose only track is a looping rotation script.
// The layout is documented in docs/formats/video.md and docs/formats/world.md.

#include "Events/TrackList.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <vector>

namespace LyN::Events {

namespace {

// The list (0x70C200): u32 track count, u32 flags, f32 frame delay, then the tracks one after the other.
constexpr u32 kSupportedVersion = 0x24;  // the shipped Bink event lists; 0x70C200
constexpr size_t kListHeaderSize = 12;
constexpr size_t kListFlagsOffset = 4;
constexpr size_t kListFrameDelayOffset = 8;
constexpr u32 kMaxTrackCount = 1024;  // [I] sanity limit of ours: the shipped lists hold a handful of tracks
constexpr u32 kListVersionInvalidFrom = 0x25;  // 0x70C200 marks a list of this version or later invalid

// A track's common header (0x790E40): 27 bytes, followed by its cues and the type's metadata, then 32 bytes of
// editor fields.
constexpr size_t kTrackHeaderSize = 27;
constexpr size_t kTrackEventCountOffset = 4;  // u16_NumEvents
constexpr size_t kTrackTypeOffset = 6;        // u8_Type
constexpr size_t kTrackSpecFlagsOffset = 7;   // u8_SpecFlags
constexpr size_t kTrackFlagsOffset = 8;       // u16_Flags
constexpr size_t kTrackChannelOffset = 10;    // m_channel (a u32 here; a u8 in version 0x1E lists)
constexpr size_t kTrackSkeletonOffset = 14;
constexpr size_t kTrackModifierOffset = 15;  // u32_Modifier
constexpr size_t kTrackParam1Offset = 19;    // u32_Param1
constexpr size_t kTrackParam2Offset = 23;    // u32_Param2
constexpr size_t kTrackEditorTailSize = 32;  // 0x790E40's editor fields
constexpr u16 kTrackFlagLoops = 0x200;       // u16_Flags: the track loops (0x791060)
constexpr u32 kChannelByteVersion = 0x1E;    // up to this list version m_channel is one byte

// Track types (u8_Type, dispatched by 0x791590). The names are ours; the exe's serializer of each type is quoted.
constexpr u8 kTrackTypeScript = 1;         // 0x839340: compiled AI scripts
constexpr u8 kTrackTypeValue2 = 2;         // 0x83DAF0: value and control points, 12 bytes
constexpr u8 kTrackTypeValue3 = 3;         // 0x83F3F0: value and control points, 16 bytes
constexpr u8 kTrackTypeValue4 = 4;         // 0x840160: value and control points, 36 bytes
constexpr u8 kTrackTypeVector7 = 7;        // 0x83C140: Vec3 plus two control Vec3s
constexpr u8 kTrackTypeVector8 = 8;        // 0x83C140
constexpr u8 kTrackTypeVector9 = 9;        // 0x83C140
constexpr u8 kTrackTypeSound = 10;         // 0x839B80: resource and SLib type
constexpr u8 kTrackTypeComment = 11;       // 0x83A100: comment, color, old parameter
constexpr u8 kTrackTypeCamera = 12;        // 0x845750 / 0x844160: camera type and interpolation
constexpr u8 kTrackTypeAnimation = 13;     // 0x83C970: animation action and playback speed
constexpr u8 kTrackTypeFloatTriples = 14;  // 0x83F290: three typed float triples
constexpr u8 kTrackTypeBlend = 17;         // 0x841DB0: spec flags, byte, blend, key, delay, start, frequency
constexpr u8 kTrackTypeSnapshot = 20;      // 0x843CA0: snapshot, may carry an offset transform
constexpr u8 kTrackTypeOli = 21;           // 0x8414A0: OLI key and owner alias; metadata 0x8415D0
constexpr u8 kTrackTypeChukStock = 22;     // 0x83B2C0: version followed by CHUK stock
constexpr u8 kTrackTypeNestedEvent = 23;   // 0x83AE20: nested event key, start frame and float in v0x24
constexpr u8 kTrackTypeBink = 24;          // 0x7965D0: Bink key and dummy; track serializer 0x796680

// A cue starts with u16 flags and u16 delay in frames (0x839230).
constexpr size_t kCueHeaderSize = 4;
constexpr u16 kCueHasPoints = 0x20;      // the cue carries an interpolation point list (0x858B80)
constexpr u16 kCueStockVariant = 0x100;  // the stock variant, which awaits its serializer (0xB61080)
constexpr u16 kCueChannelRef = 0x8000;   // an optional channel reference follows the fixed camera block
constexpr u16 kCueFlagNoOrder = 2;       // [I] a camera cue with this bit carries no order payload

// A type-1 cue (0x839340): the word count includes its own first word.
constexpr u32 kMaxScriptWords = 65536;  // [I] sanity limit of ours
constexpr u32 kWordSize = 4;

// An interpolation point list (0x858B80): u32 type, u32 point count, Vec3 points, then one time key per
// three interior points (0x8588E0).
constexpr u32 kMaxPointType = 4;
constexpr u32 kMaxPoints = 4096;  // [I] sanity limit of ours
constexpr u32 kPointListHeaderSize = 8;
constexpr size_t kPointCountOffset = 4;
constexpr u32 kPointSize = 12;  // one Vec3
constexpr u32 kTimeKeySize = 4;
constexpr u32 kPointsPerTimeKey = 3;

// Sizes of the fixed cue payloads (the serializer of each type is quoted above).
constexpr size_t kValue2Size = 12;  // 0x4EA410
constexpr size_t kValue3Size = 16;  // 0x4EA410
constexpr size_t kValue4Size = 36;  // 0x4EA410
constexpr size_t kVectorCueSize = 36;
constexpr size_t kSoundCueSize = 8;
constexpr size_t kCommentCueSize = 136;
constexpr size_t kFloatTriplesSize = 48;
constexpr size_t kBlendCueSize = 17;
constexpr size_t kNestedEventSize = 12;
constexpr size_t kSnapshotHeaderSize = 12;  // the snapshot flags are the word at +8
constexpr size_t kSnapshotFlagsOffset = 8;
constexpr u32 kSnapshotHasOffset = 1;          // the snapshot carries an offset transform
constexpr size_t kOffsetTransformSize = 0x90;  // 0x51A400

// A type-12 camera cue inside a track list (0x845750 / 0x844160). Version >= 0x21 reads interpolation points and an
// optional channel reference after the fixed block.
constexpr u16 kCameraExtendedMarker = 0xffff;  // the camera type is preceded by a version and the real camType
constexpr size_t kCameraExtendedHeaderSize = 6;  // marker already read; version u32 and camType u16
constexpr size_t kCameraExtendedTypeOffset = 4;
constexpr u16 kCameraTypeInterpolated = 1;  // camera order type 1 (0x845750 -> 0x844160)
constexpr u16 kCameraTypeOrder = 2;         // 0x844A60 chooses an order from 0x7375F0

// camera mark/version (4 + 4), inter flags (1), rotation (48), translation (12), focal value/type (4 + 4) and the
// focal interpolation parameters (8)
constexpr size_t kCameraFixedSize = 4 + 4 + 1 + 48 + 12 + 4 + 4 + 8;
constexpr size_t kChannelRefSize = 8;
constexpr size_t kOrderHeaderSize = 12;  // the order type is the word at +8
constexpr size_t kOrderTypeOffset = 8;
constexpr u32 kOrderTypeAttachedCamera = 1;  // 0x7A2440
constexpr u32 kOrderTypeCameraShake = 2;     // 0x7A3210
constexpr size_t kShakeSizeVersion2 = 48;
constexpr size_t kShakeSizeVersion1 = 44;
constexpr size_t kAttachedHeaderSize = 16;  // version, owner, channel, frame
constexpr size_t kAttachedFrameOffset = 12;
constexpr size_t kAttachedFrameDataSize = 12;  // [I] present when the frame is not zero or the version is below 2
constexpr size_t kAttachedTailSize = 1 + 4;  // 0x7A2440's byte parameter and the blend-curve flag word

// A type-13 animation cue (0x83C970): an optional 0xff mark and version, then the action and speed.
constexpr u8 kAnimationVersionMark = 0xff;
constexpr u32 kAnimationVersionLatest = 4;  // older cue variants remain separate
constexpr size_t kAnimationActionSize = 2;
constexpr size_t kAnimationOldFlagsSize = 4;
constexpr size_t kAnimationSpeedSize = 6;  // speed and start frame

// A type-21 track's metadata (0x8415D0) and a type-24 track's (0x796680).
constexpr u32 kOliMetadataVersion = 2;  // all 19 shipped Bink lists use this version
constexpr size_t kOliMetadataHeaderSize = 8;
constexpr size_t kBinkMetadataSize = 12;  // target texture, full-screen and display

// A CHUK archive (0x7AC550): 16-byte header, the low 31 bits of its size word at +8 give the payload size; the
// high bit is the archive's storage flag.
constexpr u32 kChunkTag = 0x4348554b;  // 'CHUK' as a little-endian word
constexpr size_t kChunkHeaderSize = 16;
constexpr size_t kChunkSizeOffset = 8;
constexpr u32 kChunkSizeMask = 0x7fffffffu;

// The video track's events (0x7965D0, twelve bytes on disk) and metadata (0x796680).
constexpr size_t kVideoEventSize = 12;  // flags u16, delay u16, Bink reference u32, dummy u32
constexpr size_t kVideoMetadataSize = 12;
constexpr size_t kVideoFullScreenOffset = 4;
constexpr size_t kVideoTargetOffset = 8;

// The sound track's events (0x839B80): flags u16, delay u16, resource key u32, SLib type u32.
constexpr size_t kSoundEventSize = 12;
constexpr size_t kEventDelayOffset = 2;
constexpr size_t kEventKeyOffset = 4;
constexpr size_t kSoundSlibTypeOffset = 8;
constexpr u32 kDefaultSlibType = 10;  // [I] the SLib type of a cue that stores none

// A type-1 track's events as parseEventScriptTracks reads them (0x839340): flags u16, delay u16, word count u32.
constexpr size_t kScriptCueHeaderSize = 8;
constexpr size_t kScriptWordCountOffset = 4;

// The camera cue value (0x845750 -> 0x844160) as eventCameraValue reads it.
constexpr size_t kCameraValueMinSize = 9;
constexpr u32 kCameraValueVersion = 1;
constexpr size_t kCameraValueVersionOffset = 2;
constexpr size_t kCameraValueTypeOffset = 6;  // camType 0 is a terminal marker, 1 a camera order
constexpr size_t kCameraValueFlagsOffset = 8;
constexpr size_t kCameraValueMarkOffset = 9;  // camera mark
constexpr u32 kCameraValueMark = 0xffffffff;
constexpr size_t kCameraValueInterpolationVersionOffset = 13;
constexpr size_t kCameraValueInterFlagsOffset = 17;
constexpr size_t kCameraRotationOffset = 18;  // three {type, value, param0, param1} groups
constexpr size_t kCameraRotationStride = 16;
constexpr size_t kCameraRotationValueOffset = 4;
constexpr size_t kCameraRotationParam0Offset = 8;
constexpr size_t kCameraRotationParam1Offset = 12;
constexpr u32 kMaxInterpolationType = 3;  // 1 linear, 2 hold, 3 cubic (0x6FE7E0, 0x6FE890)
constexpr size_t kCameraPositionOffset = 66;
constexpr size_t kCameraFocalOffset = 78;
constexpr size_t kCameraFocalTypeOffset = 82;
constexpr size_t kCameraFocalParam0Offset = 86;
constexpr size_t kCameraFocalParam1Offset = 90;
constexpr size_t kCameraOrderSize = 94;  // the fixed order; the interpolation point list follows it
constexpr size_t kCameraSplineTypeOffset = 94;
constexpr size_t kCameraPointCountOffset = 98;
constexpr size_t kCameraPointsOffset = 102;

// The spin script (0x839340): the compiled AI script words that call OBJ_RotateLocal. The words of the
// two shapes are listed below; the angle slots are not compared.
constexpr u32 kScriptPushOwner = 0x00190000;     // push the owner (me)
constexpr u32 kScriptBuildVector = 0x080C0000;   // build a vector
constexpr u32 kScriptPushFloat = 0x00150000;     // push a float constant (the next word holds its value)
constexpr u32 kScriptRotateLocal = 0x1BBCFFFF;   // call OBJ_RotateLocal(me, vector)
constexpr u32 kScriptRotateLocalX = 0x1BC2FFFF;  // call OBJ_RotateLocalX (0x6D1790 -> 0x6D1820)
constexpr u32 kScriptRotateLocalY = 0x1BC3FFFF;  // call OBJ_RotateLocalY (0x6D1860 -> 0x6D18F0)
constexpr u32 kScriptRotateLocalZ = 0x1BC4FFFF;  // call OBJ_RotateLocalZ (0x6D1930 -> 0x6D19C0)
constexpr size_t kSpinMinEvents = 2;  // at least one rotation event and the event that ends the track
constexpr size_t kSpinThreeFloatAngleX = 4;
constexpr size_t kSpinThreeFloatAngleY = 6;
constexpr size_t kSpinThreeFloatAngleZ = 8;
constexpr size_t kSpinOneFloatAngle = 4;
constexpr size_t kSpinOneFloatCall = 5;
constexpr size_t kSpinTrackTailSize = 12;  // u32_Modifier, u32_Param1, u32_Param2
constexpr u16 kSpinCueNotRunFlags = 6;     // 2, 4: not run

// OBJ_RotateLocal(me, vector(x, y, z)): push the owner (0x190000), build a vector
// (0x80C0000) from three float constants (0x150000 + value), call 0x1BBCFFFF. The
// Nursery's ceiling-star lights (OMNI_10, OMNI_12) call OBJ_RotateLocalY(me, angle)
// instead (token 0x1BC3FFFF, wrapper 0x6D1860 -> 0x6D18F0): the same push of the
// owner, the same 0x80C0000, one float constant, and the native calls
// OBJ_RotateLocal(me, 0, angle, 0) (0x6D1A00). The X (0x1BC2FFFF, 0x6D1790 ->
// 0x6D1820) and Z (0x1BC4FFFF, 0x6D1930 -> 0x6D19C0) forms are the same with the angle
// on that axis.
// The word table of the three-float form; the slots 4, 6 and 8 hold the angles and are not compared:
//   owner, (0), vector, float, angle X, float, angle Y, float, angle Z, call, (0)
constexpr std::array<u32, 11> kRotateLocalPattern = {
    kScriptPushOwner,   0, kScriptBuildVector, kScriptPushFloat, 0, kScriptPushFloat, 0, kScriptPushFloat, 0,
    kScriptRotateLocal, 0};

// The one-float form (X, Y or Z): slot 4 holds the angle and slot 5 the axis' call token:
//   owner, (0), vector, float, angle, call, (0)
constexpr std::array<u32, 7> kRotateAxisPattern = {kScriptPushOwner, 0, kScriptBuildVector, kScriptPushFloat, 0, 0, 0};

f32 asFloat(u32 bits) {
    f32 value;
    std::memcpy(&value, &bits, 4);
    return value;
}

bool hasExtension(const std::string& name, const char* extension) {
    const size_t length = std::strlen(extension);
    if (name.size() < length) return false;
    for (size_t i = 0; i < length; ++i)
        if (std::tolower(static_cast<unsigned char>(name[name.size() - length + i])) != extension[i]) return false;

    return true;
}

// One track's place in the list and its decoded common header.
struct TrackHeader {
    size_t start;
    u16 eventCount;
    u8 type;
    EventTrackRef track;
};

// Walks the whole list sequentially and returns every track's common header and cue boundaries; an empty vector when
// anything is unsupported or malformed. The cue payloads themselves are not decoded here, only measured.
//
// Left whole on purpose although it is long: it mirrors the one sequential reader 0x70C200. Cutting the per-type
// switch into its own function, or the interpolation point list (written out twice: the type 2/3/4 cues and the
// camera cue) into a helper, changes the instructions of the compiled function (the compiler outlines the
// pieces), so neither is done.
std::vector<TrackHeader> trackHeaders(const LyN::Resource::Resource& resource) {
    if (resource.tag() != "TRE_" && resource.tag() != "CINA") return {};
    if (resource.version() != kSupportedVersion) return {};  // the shipped Bink event lists; 0x70C200
    const auto data = resource.data();
    if (data.size() < kListHeaderSize) return {};
    const u32 trackCount = Gear::readU32(data.data());
    if (!trackCount || trackCount > kMaxTrackCount || !(Gear::readF32(data.data() + kListFrameDelayOffset) > 0))
        return {};

    // 0x70C200 reads tracks sequentially through 0x791590. The common 27-byte
    // header and 32-byte editor tail are 0x790E40; type 24 uses 0x796680,
    // type 21 uses 0x8415D0, and type 2 uses 0x83F610. Every Bink-referencing
    // TRE_ in the shipped data is version 0x24 and ends exactly after its final
    // track. Do not look for plausible header bytes inside a cue's payload.
    std::vector<TrackHeader> headers;
    size_t pos = kListHeaderSize;
    auto skip = [&](size_t bytes) -> bool {
        if (bytes > data.size() - pos) return false;
        pos += bytes;
        return true;
    };

    // 0x7AC550 reads a CHUK archive: 16-byte header and the low 31 bits of
    // its size word at +8. The high bit is the archive's storage flag.
    auto skipChunk = [&]() -> bool {
        if (pos + kChunkHeaderSize > data.size() || Gear::readU32(data.data() + pos) != kChunkTag) return false;
        return skip(kChunkHeaderSize + (Gear::readU32(data.data() + pos + kChunkSizeOffset) & kChunkSizeMask));
    };

    for (u32 index = 0; index < trackCount; ++index) {
        if (pos + kTrackHeaderSize > data.size()) return {};
        const size_t start = pos;
        const u16 eventCount = Gear::readU16(data.data() + pos + kTrackEventCountOffset);
        const u8 type = data[pos + kTrackTypeOffset];

        // 0x70C200 serializes this as u16_NumEvents with no 256-cue cap;
        // the evacuation's Shot55 CINA alone has 294 camera cues.
        headers.push_back({start, eventCount, type, {}});
        EventTrackRef& track = headers.back().track;
        track.objectIndex = Gear::readU32(data.data() + start);
        track.type = type;
        track.specFlags = data[start + kTrackSpecFlagsOffset];
        track.flags = Gear::readU16(data.data() + start + kTrackFlagsOffset);
        track.channel = Gear::readU32(data.data() + start + kTrackChannelOffset);
        track.skeleton = data[start + kTrackSkeletonOffset];
        track.modifier = Gear::readU32(data.data() + start + kTrackModifierOffset);
        track.param1 = Gear::readU32(data.data() + start + kTrackParam1Offset);
        track.param2 = Gear::readU32(data.data() + start + kTrackParam2Offset);
        pos += kTrackHeaderSize;
        u32 frame = 0;

        for (u16 i = 0; i < eventCount; ++i) {
            if (pos + kCueHeaderSize > data.size()) return {};  // 0x839230 flags and delay
            const u16 flags = Gear::readU16(data.data() + pos);
            const u16 delay = Gear::readU16(data.data() + pos + kEventDelayOffset);
            pos += kCueHeaderSize;
            EventCueRef cue;
            cue.flags = flags;
            cue.frame = frame;
            cue.payload = pos;

            // The payload of each type is measured by the sizes its serializer reads; a type that is not listed
            // here fails the whole list.
            switch (type) {
                case kTrackTypeScript: {  // 0x839340: word count includes its own first word
                    if (pos + kWordSize > data.size()) return {};
                    const u32 words = Gear::readU32(data.data() + pos);
                    if (words > kMaxScriptWords || !skip(kWordSize + size_t(words ? words - 1 : 0) * kWordSize))
                        return {};

                    break;
                }
                case kTrackTypeValue2:
                case kTrackTypeValue3:
                case kTrackTypeValue4: {  // 0x83DAF0 / 0x83F3F0 / 0x840160: value and control points
                    if (flags & kCueHasPoints) {
                        if (pos + kPointListHeaderSize > data.size()) return {};
                        const u32 pointType = Gear::readU32(data.data() + pos);
                        const u32 points = Gear::readU32(data.data() + pos + kPointCountOffset);
                        if (pointType > kMaxPointType || points > kMaxPoints) return {};

                        // 0x858B80: type, point count, Vec3 points, then one
                        // time key per three interior points (0x8588E0).
                        const u32 timeKeys = points < kPointsPerTimeKey ? 0 : (points - 2) / kPointsPerTimeKey;
                        if (!skip(kPointListHeaderSize + size_t(points) * kPointSize + size_t(timeKeys) * kTimeKeySize))
                            return {};
                    }

                    if (flags & kCueStockVariant) return {};  // 0xB61080 stock variant awaits its serializer

                    // 0x4EA410
                    size_t valueSize = kValue4Size;
                    if (type == kTrackTypeValue2) {
                        valueSize = kValue2Size;
                    } else if (type == kTrackTypeValue3) {
                        valueSize = kValue3Size;
                    }

                    if (!skip(valueSize)) return {};
                    break;
                }
                case kTrackTypeVector7:
                case kTrackTypeVector8:
                case kTrackTypeVector9:  // 0x83C140: Vec3 plus two control Vec3s since v0x21
                    if (flags & kCueStockVariant) return {};  // 0xB61080 stock variant
                    if (!skip(kVectorCueSize)) return {};
                    break;
                case kTrackTypeSnapshot: {  // 0x843CA0: snapshot may carry an offset transform
                    if (pos + kSnapshotHeaderSize > data.size()) return {};
                    const u32 snapshotFlags = Gear::readU32(data.data() + pos + kSnapshotFlagsOffset);
                    if (!skip(kSnapshotHeaderSize)) return {};
                    if ((snapshotFlags & kSnapshotHasOffset) && !skip(kOffsetTransformSize)) return {};  // 0x51A400

                    break;
                }
                case kTrackTypeSound:  // 0x839B80: resource and SLib type
                case kTrackTypeOli:    // 0x8414A0: OLI key and owner alias
                case kTrackTypeBink:   // 0x7965D0: Bink key and dummy
                    if (!skip(kSoundCueSize)) return {};
                    break;
                case kTrackTypeComment:  // 0x83A100: comment, color, old parameter
                    if (!skip(kCommentCueSize)) return {};
                    break;
                case kTrackTypeCamera: {  // 0x845750 / 0x844160: camera type and interpolation
                    if (pos + 2 > data.size()) return {};
                    u16 cameraType = Gear::readU16(data.data() + pos);
                    pos += 2;
                    if (cameraType == kCameraExtendedMarker) {
                        if (pos + kCameraExtendedHeaderSize > data.size()) return {};
                        cameraType = Gear::readU16(data.data() + pos + kCameraExtendedTypeOffset);
                        pos += kCameraExtendedHeaderSize;  // version and camType
                    }

                    if (!skip(1)) return {};  // camera flags
                    if (!(flags & kCueFlagNoOrder)) {
                        if (cameraType == kCameraTypeInterpolated) {
                            // camera mark/version, inter flags, rotation, translation,
                            // focal value/type and focal interpolation parameters
                            if (!skip(kCameraFixedSize)) return {};

                            // Version >= 0x21 reads interpolation points and
                            // optional channel reference after the fixed block.
                            // 0x844160 -> 0x858B80 / 0x8588E0.
                            if (flags & kCueHasPoints) {
                                if (pos + kPointListHeaderSize > data.size()) return {};
                                const u32 pointType = Gear::readU32(data.data() + pos);
                                const u32 points = Gear::readU32(data.data() + pos + kPointCountOffset);
                                if (pointType > kMaxPointType || points > kMaxPoints) return {};
                                const u32 timeKeys = points < kPointsPerTimeKey ? 0 : (points - 2) / kPointsPerTimeKey;
                                if (!skip(kPointListHeaderSize + size_t(points) * kPointSize +
                                          size_t(timeKeys) * kTimeKeySize))
                                    return {};
                            }

                            if ((flags & kCueChannelRef) && !skip(kChannelRefSize)) return {};
                            if (flags & kCueStockVariant) return {};  // 0xB61080 stock variant
                        } else if (cameraType == kCameraTypeOrder) {
                            // 0x844A60 chooses an order from 0x7375F0. The
                            // order type 2's camera shake is 0x7A3210;
                            // order type 1's attached camera is 0x7A2440.
                            if (pos + kOrderHeaderSize > data.size()) return {};
                            const u32 orderType = Gear::readU32(data.data() + pos + kOrderTypeOffset);
                            pos += kOrderHeaderSize;
                            if (pos + 4 > data.size()) return {};
                            const u32 orderVersion = Gear::readU32(data.data() + pos);

                            if (orderType == kOrderTypeCameraShake) {
                                if (!skip(orderVersion > 1 ? kShakeSizeVersion2 : kShakeSizeVersion1)) return {};
                            } else if (orderType == kOrderTypeAttachedCamera) {
                                if (pos + kAttachedHeaderSize > data.size()) return {};
                                const u32 orderFrame = Gear::readU32(data.data() + pos + kAttachedFrameOffset);
                                pos += kAttachedHeaderSize;  // version, owner, channel, frame
                                if ((orderFrame != 0 || orderVersion < 2) && !skip(kAttachedFrameDataSize)) return {};
                                if (pos + kAttachedTailSize > data.size()) return {};
                                pos += 1;  // 0x7A2440's byte parameter
                                const u32 hasBlendCurve = Gear::readU32(data.data() + pos);
                                if (!skip(4) || hasBlendCurve) return {};  // 0xB61080
                                if (orderVersion > 2 && !skip(4)) return {};
                            } else {
                                return {};
                            }
                        } else if (cameraType != 0) {
                            return {};
                        }
                    }

                    break;
                }
                case kTrackTypeAnimation: {  // 0x83C970: animation action and playback speed
                    if (pos + 1 > data.size()) return {};
                    const u8 mark = data[pos++];
                    const u32 version =
                        mark == kAnimationVersionMark && pos + 4 <= data.size() ? Gear::readU32(data.data() + pos) : 0;

                    if (mark == kAnimationVersionMark) pos += 4;
                    if (version > kAnimationVersionLatest) return {};
                    if (version < kAnimationVersionLatest && mark == kAnimationVersionMark && !skip(1)) return {};
                    if (!skip(kAnimationActionSize)) return {};                              // action
                    if (version > 1 && !skip(kAnimationOldFlagsSize)) return {};             // old flags
                    if (version > 2 && !skip(kAnimationSpeedSize)) return {};                // speed and start frame
                    if (version < kAnimationVersionLatest) return {};  // older cue variants remain separate

                    break;
                }
                case kTrackTypeFloatTriples:  // 0x83F290: three typed float triples
                    if (!skip(kFloatTriplesSize)) return {};
                    break;
                case kTrackTypeBlend:  // 0x841DB0: spec flags, byte, blend, key, delay, start, frequency
                    if (!skip(kBlendCueSize)) return {};
                    break;
                case kTrackTypeChukStock:  // 0x83B2C0: version followed by CHUK stock
                    if (!skip(4) || !skipChunk()) return {};
                    break;
                case kTrackTypeNestedEvent:  // 0x83AE20: nested event key, start frame and float in v0x24
                    if (!skip(kNestedEventSize)) return {};
                    break;
                default:
                    return {};  // an untraced serializer, never skip by scanning
            }

            cue.payloadSize = pos - cue.payload;
            track.cues.push_back(cue);
            frame += delay;
        }

        track.durationFrames = frame;
        track.metadata = pos;
        if (type == kTrackTypeOli) {
            // 0x8415D0: metadata version/flags followed by its CHUK stock.
            // The 19 shipped Bink lists all use version 2 here.
            if (pos + kOliMetadataHeaderSize > data.size() || Gear::readU32(data.data() + pos) != kOliMetadataVersion)
                return {};
            pos += kOliMetadataHeaderSize;
            if (!skipChunk()) return {};
        } else if (type == kTrackTypeBink) {
            if (!skip(kBinkMetadataSize)) return {};  // target texture, full-screen and display
        }

        track.metadataSize = pos - track.metadata;
        if (!skip(kTrackEditorTailSize)) return {};  // 0x790E40's editor fields
    }

    if (pos != data.size()) return {};
    return headers;
}

}  // namespace

std::optional<EventTimeline> parseEventTimeline(const LyN::Resource::Resource& resource) {
    const auto headers = trackHeaders(resource);
    if (headers.empty()) return std::nullopt;
    EventTimeline result;
    result.flags = Gear::readU32(resource.data().data() + kListFlagsOffset);
    result.frameDelay = Gear::readF32(resource.data().data() + kListFrameDelayOffset);
    result.tracks.reserve(headers.size());
    for (const TrackHeader& header : headers) result.tracks.push_back(header.track);

    return result;
}

std::optional<EventCameraValue> eventCameraValue(const LyN::Resource::Resource& trackList, const EventCueRef& cue) {
    const auto data = trackList.data();
    const size_t payload = cue.payload;
    if (payload > data.size() || cue.payloadSize > data.size() - payload || cue.payloadSize < kCameraValueMinSize ||
        Gear::readU16(data.data() + payload) != kCameraExtendedMarker ||
        Gear::readU32(data.data() + payload + kCameraValueVersionOffset) != kCameraValueVersion)
        return std::nullopt;

    // 0x845750: type zero has no order payload; the last key of each of the
    // nine shipped camera CINA tracks is this terminal cue.
    if (Gear::readU16(data.data() + payload + kCameraValueTypeOffset) == 0) return std::nullopt;
    if (cue.payloadSize < kCameraOrderSize ||
        Gear::readU16(data.data() + payload + kCameraValueTypeOffset) != kCameraTypeInterpolated ||
        Gear::readU32(data.data() + payload + kCameraValueMarkOffset) != kCameraValueMark ||
        Gear::readU32(data.data() + payload + kCameraValueInterpolationVersionOffset) != 2 ||
        data[payload + kCameraValueInterFlagsOffset] != 0)
        return std::nullopt;
    EventCameraValue value;
    value.flags = data[payload + kCameraValueFlagsOffset];

    // 0x844160 reads each m_Rot*.m_type followed by its value and two
    // interpolation parameters. 0x6FE7E0 evaluates type 1 linearly, type
    // 2 as a hold and type 3 as a cubic (0x6FE890). The outgame menu's
    // fixed/transition camera orders use types 2 and 3 respectively.
    f32* angles[] = {&value.rotationDegrees.x, &value.rotationDegrees.y, &value.rotationDegrees.z};
    for (size_t axis = 0; axis < 3; ++axis) {
        const size_t at = payload + kCameraRotationOffset + axis * kCameraRotationStride;
        value.rotationType[axis] = Gear::readU32(data.data() + at);
        if (value.rotationType[axis] < 1 || value.rotationType[axis] > kMaxInterpolationType) return std::nullopt;
        *angles[axis] = Gear::readF32(data.data() + at + kCameraRotationValueOffset);
        value.rotationParam0[axis] = Gear::readF32(data.data() + at + kCameraRotationParam0Offset);
        value.rotationParam1[axis] = Gear::readF32(data.data() + at + kCameraRotationParam1Offset);
    }

    value.position = {Gear::readF32(data.data() + payload + kCameraPositionOffset),
                      Gear::readF32(data.data() + payload + kCameraPositionOffset + 4),
                      Gear::readF32(data.data() + payload + kCameraPositionOffset + 8)};
    value.focal = Gear::readF32(data.data() + payload + kCameraFocalOffset);
    value.focalType = Gear::readU32(data.data() + payload + kCameraFocalTypeOffset);
    if (value.focalType < 1 || value.focalType > kMaxInterpolationType) return std::nullopt;
    value.focalParam0 = Gear::readF32(data.data() + payload + kCameraFocalParam0Offset);
    value.focalParam1 = Gear::readF32(data.data() + payload + kCameraFocalParam1Offset);
    if (cue.flags & kCueHasPoints) {
        // 0x844160 -> 0x858B80: the interpolation point list follows the
        // fixed 94-byte order. CineEVT_CAM01-02 carries type 2 with two
        // Vec3 handles for 0x858630's cubic camera path.
        if (cue.payloadSize < kCameraPointsOffset) return std::nullopt;
        value.translationSplineType = Gear::readU32(data.data() + payload + kCameraSplineTypeOffset);
        const u32 count = Gear::readU32(data.data() + payload + kCameraPointCountOffset);
        if (count > kMaxPoints || cue.payloadSize < kCameraPointsOffset + size_t(count) * kPointSize)
            return std::nullopt;
        value.translationControls.reserve(count);
        for (u32 i = 0; i < count; ++i) {
            const u8* controlPoint = data.data() + payload + kCameraPointsOffset + i * kPointSize;
            value.translationControls.push_back(
                {Gear::readF32(controlPoint), Gear::readF32(controlPoint + 4), Gear::readF32(controlPoint + 8)});
        }
    }

    return value;
}

std::vector<EventVideoTrack> parseEventVideoTracks(const LyN::Resource::Resource& resource,
                                                   const LyN::BigFile::Library& library) {
    std::vector<EventVideoTrack> found;
    const auto data = resource.data();
    const auto headers = trackHeaders(resource);

    if (headers.empty()) return found;
    const f32 frameDelay = Gear::readF32(data.data() + kListFrameDelayOffset);

    // The video serializer is 0x796680; each cue is 0x7965D0. Verify the
    // resolved clip keys as well as the common header before accepting it.
    for (size_t index = 0; index < headers.size(); ++index) {
        const auto& [start, eventCount, type, trackRef] = headers[index];
        (void)trackRef;
        if (type != kTrackTypeBink || eventCount == 0) continue;
        const size_t events = start + kTrackHeaderSize;
        const size_t metadata = events + size_t(eventCount) * kVideoEventSize;
        if (metadata + kVideoMetadataSize > data.size()) continue;
        const u32 targetStored = Gear::readU32(data.data() + metadata);
        const u32 targetKey = resource.keyAt(metadata, targetStored);
        const u32 fullScreen = Gear::readU32(data.data() + metadata + kVideoFullScreenOffset);
        const u32 videoTarget = Gear::readU32(data.data() + metadata + kVideoTargetOffset);

        if (fullScreen > 1 || (targetKey && !hasExtension(library.nameOf(targetKey), ".tex"))) continue;

        EventVideoTrack track;
        track.trackIndex = u32(index);
        track.objectIndex = Gear::readU32(data.data() + start);
        track.flags = Gear::readU16(data.data() + start + kTrackFlagsOffset);
        track.fullScreen = fullScreen != 0;
        track.targetKey = targetKey;
        track.videoTarget = videoTarget;
        track.frameDelay = frameDelay;
        u32 frame = 0;
        bool hasBink = false;
        bool valid = true;

        for (u16 i = 0; i < eventCount; ++i) {
            const size_t event = events + size_t(i) * kVideoEventSize;
            const u32 stored = Gear::readU32(data.data() + event + kEventKeyOffset);
            const u32 clipKey = resource.keyAt(event + kEventKeyOffset, stored);

            if (clipKey && !hasExtension(library.nameOf(clipKey), ".bik")) {
                valid = false;
                break;
            }

            if (clipKey) hasBink = true;
            track.cues.push_back({clipKey, frame, Gear::readU16(data.data() + event)});
            frame += Gear::readU16(data.data() + event + kEventDelayOffset);
        }

        if (!valid || !hasBink) continue;
        track.durationFrames = frame;
        found.push_back(std::move(track));
    }

    return found;
}

std::vector<EventSoundTrack> parseEventSoundTracks(const LyN::Resource::Resource& resource,
                                                   const LyN::BigFile::Library& library) {
    std::vector<EventSoundTrack> found;
    const auto data = resource.data();
    const auto headers = trackHeaders(resource);

    if (headers.empty()) return found;
    const f32 frameDelay = Gear::readF32(data.data() + kListFrameDelayOffset);
    for (size_t index = 0; index < headers.size(); ++index) {
        const auto& [start, eventCount, type, trackRef] = headers[index];
        (void)trackRef;
        if (type != kTrackTypeSound || eventCount == 0) continue;
        const size_t events = start + kTrackHeaderSize;
        if (events + size_t(eventCount) * kSoundEventSize > data.size() ||
            (index + 1 < headers.size() && events + size_t(eventCount) * kSoundEventSize > headers[index + 1].start))
            continue;
        EventSoundTrack track;
        track.trackIndex = u32(index);
        track.objectIndex = Gear::readU32(data.data() + start);
        track.flags = Gear::readU16(data.data() + start + kTrackFlagsOffset);
        track.frameDelay = frameDelay;
        u32 frame = 0;
        bool valid = true;
        for (u16 i = 0; i < eventCount; ++i) {
            const size_t event = events + size_t(i) * kSoundEventSize;
            const u32 stored = Gear::readU32(data.data() + event + kEventKeyOffset);
            const u32 key = resource.keyAt(event + kEventKeyOffset, stored);
            const u32 slibType = Gear::readU32(data.data() + event + kSoundSlibTypeOffset);

            if (key && library.nameOf(key).empty()) {
                valid = false;
                break;
            }

            track.cues.push_back(
                {key, frame, slibType ? slibType : kDefaultSlibType, Gear::readU16(data.data() + event)});
            frame += Gear::readU16(data.data() + event + kEventDelayOffset);
        }

        if (valid) {
            track.durationFrames = frame;
            found.push_back(std::move(track));
        }
    }

    return found;
}

std::vector<EventScriptTrack> parseEventScriptTracks(const LyN::Resource::Resource& resource) {
    std::vector<EventScriptTrack> found;
    const auto data = resource.data();
    const auto headers = trackHeaders(resource);

    if (headers.empty()) return found;
    const f32 frameDelay = Gear::readF32(data.data() + kListFrameDelayOffset);
    for (size_t index = 0; index < headers.size(); ++index) {
        const auto& [start, eventCount, type, trackRef] = headers[index];
        (void)trackRef;
        if (type != kTrackTypeScript) continue;
        const size_t end = index + 1 < headers.size() ? headers[index + 1].start : data.size();
        size_t cursor = start + kTrackHeaderSize;
        EventScriptTrack track;

        track.trackIndex = u32(index);
        track.objectIndex = Gear::readU32(data.data() + start);
        track.flags = Gear::readU16(data.data() + start + kTrackFlagsOffset);
        track.frameDelay = frameDelay;
        u32 frame = 0;
        bool valid = true;
        for (u16 i = 0; i < eventCount; ++i) {
            if (cursor + kScriptCueHeaderSize > end) {
                valid = false;
                break;
            }

            const u16 flags = Gear::readU16(data.data() + cursor);
            const u16 delay = Gear::readU16(data.data() + cursor + kEventDelayOffset);
            const u32 words = Gear::readU32(data.data() + cursor + kScriptWordCountOffset);

            cursor += kScriptCueHeaderSize;

            // 0x839340 stores the count as the first word of a run-time array
            // and reads count-1 bytecode words. A zero count is an empty cue.
            const size_t serialized = words ? size_t(words - 1) * kWordSize : 0;
            if (words > kMaxScriptWords || serialized > end - cursor) {
                valid = false;
                break;
            }

            EventScriptCue cue;
            cue.frame = frame;
            cue.flags = flags;
            cue.words.reserve(words ? words - 1 : 0);
            for (u32 j = 1; j < words; ++j) {
                cue.words.push_back(Gear::readU32(data.data() + cursor));
                cursor += kWordSize;
            }

            track.cues.push_back(std::move(cue));
            frame += delay;
        }

        if (valid && cursor + kTrackEditorTailSize <= end) {
            track.durationFrames = frame;
            found.push_back(std::move(track));
        }
    }

    return found;
}

std::optional<EventSpin> parseEventSpin(const LyN::Resource::Resource& resource) {
    resource.expectTag("TRE_");
    const u32 version = resource.version();
    if (version >= kListVersionInvalidFrom) return std::nullopt;  // a later layout; 0x70C200 marks the list invalid
    LyN::Resource::Reader reader(resource.data());
    const u32 trackCount = reader.readU32();  // u32_NumTracks
    const u32 listFlags = reader.readU32();   // m_Flags
    const f32 frameDelay = reader.readF32();  // m_FrameDelay: seconds per event frame

    // One track only: the editor fields after a track's events aren't decoded, so a second
    // track can't be reached.
    if (trackCount != 1 || (listFlags & 2) || !(frameDelay > 0)) return std::nullopt;

    const u32 objectIndex = reader.readU32();  // u32_ObjIdx: 0, the object that owns the list
    const u16 eventCount = reader.readU16();   // u16_NumEvents
    const u8 type = reader.readU8();           // u8_Type: 1, events that run AI scripts (0x791590)

    if (objectIndex != 0 || type != kTrackTypeScript || eventCount < kSpinMinEvents) return std::nullopt;
    reader.readU8();                          // u8_SpecFlags
    const u16 trackFlags = reader.readU16();  // u16_Flags: 0x200 loops (0x791060)
    if (version == kChannelByteVersion)
        reader.readU8();
    else
        reader.readU32();  // m_channel
    reader.readU8();       // the skeleton byte
    reader.skip(kSpinTrackTailSize);  // u32_Modifier, u32_Param1, u32_Param2
    if (!(trackFlags & kTrackFlagLoops)) return std::nullopt;  // plays once: not a spin

    // Events (0x839230, 0x839340): u16_Flags, a delay in frames, then the script's word count
    // and all but its first word. The last event only ends the track; the others run in turn.
    EventSpin spin;
    u32 frames = 0;
    for (u16 eventIndex = 0; eventIndex < eventCount; eventIndex++) {
        const u16 flags = reader.readU16();
        const u16 delay = reader.readU16();
        const u32 wordCount = reader.readU32();
        std::vector<u32> words(wordCount > 0 ? wordCount - 1 : 0);

        for (u32& word : words) word = reader.readU32();
        if (eventIndex + 1 == eventCount) break;
        frames += delay;
        if (words.empty()) continue;

        if (flags & kSpinCueNotRunFlags) return std::nullopt;  // 2, 4: not run
        if (words.size() == kRotateLocalPattern.size()) {
            for (size_t i = 0; i < kRotateLocalPattern.size(); i++)
                if (i != kSpinThreeFloatAngleX && i != kSpinThreeFloatAngleY && i != kSpinThreeFloatAngleZ &&
                    words[i] != kRotateLocalPattern[i])
                    return std::nullopt;
            spin.step += Gear::Vec3{asFloat(words[kSpinThreeFloatAngleX]), asFloat(words[kSpinThreeFloatAngleY]),
                                    asFloat(words[kSpinThreeFloatAngleZ])};
        } else if (words.size() == kRotateAxisPattern.size()) {
            for (size_t i = 0; i < kRotateAxisPattern.size(); i++)
                if (i != kSpinOneFloatAngle && i != kSpinOneFloatCall && words[i] != kRotateAxisPattern[i])
                    return std::nullopt;
            const f32 angle = asFloat(words[kSpinOneFloatAngle]);
            switch (words[kSpinOneFloatCall]) {
                case kScriptRotateLocalX:
                    spin.step += Gear::Vec3{angle, 0, 0};
                    break;  // OBJ_RotateLocalX
                case kScriptRotateLocalY:
                    spin.step += Gear::Vec3{0, angle, 0};
                    break;  // OBJ_RotateLocalY
                case kScriptRotateLocalZ:
                    spin.step += Gear::Vec3{0, 0, angle};
                    break;  // OBJ_RotateLocalZ
                default:
                    return std::nullopt;
            }
        } else {
            return std::nullopt;
        }
    }

    spin.period = f32(frames) * frameDelay;
    if (!(spin.period > 0) || (spin.step.x == 0 && spin.step.y == 0 && spin.step.z == 0)) return std::nullopt;
    return spin;
}

}  // namespace LyN::Events
