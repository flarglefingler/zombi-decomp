// zd_bink: the Bink video, event-list (TRE_), cinematic-list (CINA) and event-component (EVE) checks, without a window.
// Each option is one check that prints what the data holds or what the engine does with it, and fails (exit 1) when
// the expected result is not met:
//   - a clip's decoded frame and its FNV hash (the default run checks four shipped clips), the audio audit of all
//     20 clips and the full-screen worker's clock (0x6AF890);
//   - the event lists' tracks, cues, script words, sound and video tracks, flags and hex dumps (--tracks,
//     --script-cues, --event-types, --event-audit, --event-hex, --animation-signals, --cina-users);
//   - the event transport on a list (--transport-check, --transport-sound-check) and an event object played from
//     frame 0 (--event-play-check, --cina-play-check, --event-pose-check, --event-sound-check, --event-param-check,
//     --event-walk-check), the boot sequence (--startup-check) and the snapshot track (--snapshot-check);
//   - the audits of every shipped list (--event-lists-check, --cina-lists-check, --event-components-check).
// Specs: docs/formats/video.md (the clips, the lists, the tracks and the checks), docs/formats/sound.md (SA-020).
// Was: Host/Tools/Bink/Bink.cpp (one source file; only its folder was folded into Host/Tools).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "Gear/Logging/Fatal.h"
#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "AiNative/ClassRegistrator.h"
#include "EdgeAnimation/AnimationTrackList.h"
#include "Bink/BinkStream.h"
#include "BootEnvironment/boot_sequence.h"
#include "Events/EventModifier.h"
#include "Events/TrackList.h"
#include "Events/Tracks/Snapshot.h"
#include "Objects/GameObject.h"
#include "Objects/Object.h"
#include "Resource/ResourceContainer.h"
#include "RenderParams/RenderParamsModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"

namespace {

// FNV-1a, 64 bit: the hash of a decoded frame's planes (the expected values of the default run are its results)
constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ull;
constexpr uint64_t kFnvPrime = 1099511628211ull;

// The host's clocks: one frame of the 60 Hz game as the engine's float and as the headless runs' double
constexpr f32 kFrameSeconds = 1.0f / 60.0f;
constexpr double kHostStepSeconds = 1.0 / 60.0;
constexpr int kFramesPerSecond = 60;

// The event track types the checks name (the table is in Events/TrackList.cpp), with the exe's reader of each
constexpr u8 kTrackTypePosition = 2;  // 0x83DAF0: value and control points, 12-byte payload
constexpr u8 kTrackTypeQuaternion = 3;  // 0x83F3F0: value and control points, 16-byte payload
constexpr u8 kTrackTypeScale = 4;  // 0x840160: value and control points, 36-byte payload
constexpr u8 kTrackTypeVector7 = 7;  // 0x83C140: a float parameter (types 7 to 9 are set on a modifier)
constexpr u8 kTrackTypeVector9 = 9;  // 0x83C140: the last of the parameter tracks
constexpr u8 kTrackTypeSound = 10;  // 0x839B80: resource and SLib type
constexpr u8 kTrackTypeCamera = 12;  // 0x845750 / 0x844160: camera type and interpolation
constexpr u8 kTrackTypeFloatTriples = 14;  // 0x83F290: three typed float triples
constexpr u8 kTrackTypeAnimation = 17;  // 0x841DB0 / 0x841F30: spec flags, blend, key, delay, start, frequency
constexpr u8 kTrackTypeOli = 21;  // 0x8414A0: OLI key and owner alias
constexpr u8 kTrackTypeChukStock = 22;  // 0x83B2C0: version followed by CHUK stock
constexpr u8 kTrackTypeNestedEvent = 23;  // 0x83AE20: nested event key, start frame and float

// The cue payloads of the types above, in bytes
constexpr unsigned kPositionPayloadSize = 12;
constexpr unsigned kQuaternionPayloadSize = 16;
constexpr unsigned kScalePayloadSize = 36;
constexpr unsigned kFloatTriplesPayloadSize = 48;  // three triples of 16 bytes
constexpr int kFloatTripleCount = 3;
constexpr int kFloatTripleSize = 16;  // a triple: its type word, then its floats

// The animation cue's payload (0x841F30), 17 bytes (the same fields as Events/Tracks/TracksAnimation.cpp)
constexpr size_t kAnimationPayloadSize = 17;
constexpr size_t kSpecFlagsOffset = 0;  // the spec flags (u16)
constexpr size_t kBlendFramesOffset = 3;  // the blend length in frames (u16)
constexpr size_t kAnimationKeyOffset = 5;  // the animation's resource key (u32, resolved by keyAt)
constexpr size_t kPreviousElapsedFramesOffset = 9;  // [I] the frames the previous cue had run (u16)
constexpr size_t kStartFrameOffset = 11;  // the start frame (u16)
constexpr size_t kFrequencyOffset = 13;  // the cue frequency (f32)
constexpr u16 kSpecFlagRootMotion = 4;  // the animation's magic box moves the bound object (0x841F30)

// The cue record's flags
constexpr u16 kCueFlagInactive = 2;  // [I] such a cue carries no animation (the transport skips flags & 6)

// The camera cue (type 12): its first u16 is the camera type, or a marker when the type follows (0x845750)
constexpr size_t kCameraMarkSize = 2;
constexpr u16 kCameraExtendedMark = 0xffff;  // the camera type is the u16 at +6 of an 8-byte payload
constexpr size_t kCameraExtendedSize = 8;
constexpr size_t kCameraExtendedTypeOffset = 6;
constexpr unsigned kCameraTypeOrder = 1;  // the type whose order the camera value decodes (eventCameraValue)

// A nested event cue (type 23) starts with the nested list's key
constexpr size_t kNestedEventKeySize = 4;

// The binding types of an EVE component (Events/EventModifier.cpp)
constexpr u32 kBindingTypeLevelObject = 1;  // a direct OBJ pointer

// A parameter track (types 7 to 9) is a float, a colour or a vector set on a modifier of the bound object
constexpr u8 kFirstParameterTrackType = kTrackTypeVector7;
constexpr u8 kLastParameterTrackType = kTrackTypeVector9;

// What the audits of the shipped data expect (docs/formats/video.md)
constexpr size_t kExpectedBinkClips = 20;  // the .bik clips of the data
constexpr size_t kExpectedBinkEventLists = 19;  // the lists that reference a Bink clip
constexpr unsigned kExpectedBinkEventComponents = 19;
constexpr unsigned kExpectedAllEventComponents = 250;  // every .eve component of the data
constexpr size_t kMinimumWalkersMoved = 10;  // the evacuation film's crowd walks (docs/formats/video.md)

// The event component's own header (0x70C200's input): the TRE_ list's key is a reference at +0x12
constexpr size_t kEventListKeyOffset = 0x12;
constexpr size_t kMinimumEventComponentSize = 0x16;  // the key's offset and its 4 bytes

// The snapshot cue's m_snapFlags (Events/Tracks/Snapshot.h, 0x842CB0)
constexpr u32 kSnapPosition = 0x4;  // takes the source's position
constexpr u32 kSnapRotation = 0x8;  // takes the source's rotation
constexpr u32 kSnapScale = 0x10;  // takes the source's scale
constexpr u32 kSnapInterpolate = 0x20;  // between keys: goes part of the way to the next key
constexpr f32 kQuarterTurnRadians = 1.5707964f;
constexpr f32 kDegreesPerRadian = 57.29578f;
constexpr f32 kSnapshotTolerance = 1e-3f;  // the check's tolerance on positions, angles and scales

// The play flag of the full-screen worker that makes 0x6AF890 call BinkSetWillLoop(1) (LyN/Bink/BinkPlayer.h)
constexpr u32 kPlayFlagWillLoop = 0x40;

// The full-screen worker check: the clip is updated at the host clock, 1/60 s a step, with one late update
constexpr int kMaxWorkerUpdates = 100000;  // the check fails when the clip does not finish by then
constexpr int kLateUpdate = 30;  // the update that is half a second late (frames skipped)
constexpr double kLateUpdateSeconds = 0.5;
constexpr int kFirstPrintedUpdates = 3;  // updates 1 to 3 print, and the late one with its neighbours

// The boot sequence check: one minute of host frames at most
constexpr int kMaxStartupFrames = 3600;

// The event object playbacks
constexpr int kPlaybackFrames = 60;  // --event-play-check plays one second
constexpr int kSampledBoneLimit = 10;  // the skeleton listing samples bone 10 (or the last one)
constexpr int kWalkAuthoredFrame = 1;  // the frame the walkers stand where they were authored
constexpr f32 kWalkEndTolerance = 0.05f;  // metres: a walker ends on its authored spot within this
constexpr f32 kWalkMinimumDistance = 0.5f;  // metres: a walker has walked when it moved more than this

// The transport checks
constexpr int kMaxTransportFrames = 20000;  // a list must finish by then
constexpr int kSoundCheckFrames = 150;  // --transport-sound-check runs 2.5 seconds
constexpr int kSoundProbeFirst = 30;  // the frames (1-based) it reports around: 30, 60 and the last
constexpr int kSoundProbeSecond = 60;
constexpr size_t kMaxPrintedTracks = 8;  // the tracks it reports
constexpr f32 kSoundStartSkip = 0.1f;  // the sound track's apply skips a looping wave's first 0.1 s (0x5CA3F0)

uint64_t frameHash(const LyN::Bink::Frame& frame) {
    uint64_t hash = kFnvOffsetBasis;
    auto hashPlane = [&hash](const std::vector<u8>& plane) {
        for (u8 byteValue : plane) {
            hash ^= byteValue;
            hash *= kFnvPrime;
        }
    };

    hashPlane(frame.y);
    hashPlane(frame.u);
    hashPlane(frame.v);
    hashPlane(frame.a);

    return hash;
}

uint64_t check(const LyN::BigFile::Library& library, std::string_view name, int frameNumber) {
    u32 key = library.keyByName(name);
    if (!key) throw std::runtime_error("Bink clip not found: " + std::string(name));
    auto clipBytes = library.read(key);
    if (!clipBytes) throw std::runtime_error("Bink clip unreadable: " + std::string(name));

    LyN::Bink::Stream video(std::move(*clipBytes));
    if (Gear::traceOn(Gear::Channel::Bink))
        std::cerr << name << " audio tracks " << video.audioTrackCount() << " first rate " << video.audioSampleRate()
                  << " channels " << video.audioChannels() << '\n';

    LyN::Bink::Frame frame;
    for (int i = 0; i <= frameNumber; ++i)
        if (!video.nextFrame(frame)) throw std::runtime_error("Bink clip ended before requested frame");

    const uint64_t hash = frameHash(frame);
    std::cout << name << " frame " << frameNumber << " " << frame.width << "x" << frame.height << " time " << std::fixed
              << std::setprecision(3) << frame.time << " fnv64 " << std::hex << std::setw(16) << std::setfill('0')
              << hash << std::dec << " audio_chunks " << video.takeAudio().size() << "\n";

    return hash;
}

void listTracks(const LyN::BigFile::Library& library, std::string_view name) {
    const u32 key = library.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto listBytes = library.read(key);
    if (!listBytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));

    const LyN::Resource::Resource resource(std::move(*listBytes));
    const auto scriptTracks = LyN::Events::parseEventScriptTracks(resource);
    for (const auto& track : scriptTracks) {
        size_t bytecodeWords = 0;
        for (const auto& cue : track.cues) bytecodeWords += cue.words.size();

        std::cout << name << " track " << track.trackIndex << " script object " << track.objectIndex << " cues "
                  << track.cues.size() << " words " << bytecodeWords << "\n";
    }

    const auto soundTracks = LyN::Events::parseEventSoundTracks(resource, library);
    for (const auto& track : soundTracks) {
        std::cout << name << " track " << track.trackIndex << " sound object " << track.objectIndex << "\n";
        for (const auto& cue : track.cues)
            if (cue.resourceKey)
                std::cout << "  frame " << cue.frame << " type " << cue.slibType << " sound "
                          << library.nameOf(cue.resourceKey) << "\n";
    }

    // The parameter tracks (types 7, 8, 9: a float, a colour, a vector set on a modifier of the
    // bound object, 0x83C3F0): their header words as serialized
    if (const auto timeline = LyN::Events::parseEventTimeline(resource)) {
        for (size_t i = 0; i < timeline->tracks.size(); ++i) {
            const LyN::Events::EventTrackRef& trackRef = timeline->tracks[i];
            if (trackRef.type < kFirstParameterTrackType || trackRef.type > kLastParameterTrackType) continue;

            std::cout << name << " track " << i << " parameter type " << unsigned(trackRef.type) << " object "
                      << trackRef.objectIndex << std::hex << " flags " << trackRef.flags << " channel "
                      << trackRef.channel << " modifier " << trackRef.modifier << " param1 " << trackRef.param1
                      << " param2 " << trackRef.param2 << std::dec << "\n";
        }
    }

    const auto videoTracks = LyN::Events::parseEventVideoTracks(resource, library);
    for (const auto& track : videoTracks) {
        std::cout << name << " track " << track.trackIndex << " video object " << track.objectIndex << " full "
                  << track.fullScreen << " target " << library.nameOf(track.targetKey) << " mode " << track.videoTarget
                  << "\n";
        for (const auto& cue : track.cues)
            if (cue.clipKey) std::cout << "  frame " << cue.frame << " clip " << library.nameOf(cue.clipKey) << "\n";
    }
}

void scriptCues(const LyN::BigFile::Library& library, std::string_view name) {
    const u32 key = library.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto listBytes = library.read(key);
    if (!listBytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));

    const LyN::Resource::Resource resource(std::move(*listBytes));
    for (const auto& track : LyN::Events::parseEventScriptTracks(resource)) {
        for (size_t i = 0; i < track.cues.size(); ++i) {
            const auto& cue = track.cues[i];
            if (cue.words.empty()) continue;

            std::cout << name << " track " << track.trackIndex << " cue " << i << " frame " << cue.frame;
            for (u32 word : cue.words)
                std::cout << ' ' << std::hex << std::setw(8) << std::setfill('0') << word << std::dec;
            std::cout << '\n';
        }
    }
}

void allScriptCues(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seen;
    for (const auto& archive : library.archives())
        for (const auto& entry : archive->entries())
            if (seen.insert(entry.key).second && entry.name.size() >= 4 &&
                entry.name.substr(entry.name.size() - 4) == ".tre")
                scriptCues(library, entry.name);
}

void eventTypes(const LyN::BigFile::Library& library, std::string_view name) {
    const u32 key = library.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto listBytes = library.read(key);
    if (!listBytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));

    const auto timeline = LyN::Events::parseEventTimeline(LyN::Resource::Resource(std::move(*listBytes)));
    if (!timeline) throw std::runtime_error("TRE list has an unsupported serializer");

    // type -> (the tracks of that type, their cues)
    std::map<unsigned, std::pair<u32, u32>> countsByType;
    for (const auto& track : timeline->tracks) {
        auto& tally = countsByType[track.type];
        ++tally.first;
        tally.second += u32(track.cues.size());
    }

    for (const auto& [type, count] : countsByType)
        std::cout << name << " type " << type << " tracks " << count.first << " cues " << count.second << '\n';
}

void eventAudit(const LyN::BigFile::Library& library, std::string_view name) {
    const u32 key = library.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto listBytes = library.read(key);
    if (!listBytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));

    const LyN::Resource::Resource resource(std::move(*listBytes));
    const auto timeline = LyN::Events::parseEventTimeline(resource);
    if (!timeline) throw std::runtime_error("TRE list has an unsupported serializer");

    // (type, flags) -> count; the rotation channels' (channel, type word) -> count
    std::map<std::pair<unsigned, unsigned>, size_t> trackFlags;
    std::map<std::pair<unsigned, unsigned>, size_t> cueFlags;
    std::map<std::pair<unsigned, unsigned>, size_t> channelTypes;

    for (const auto& track : timeline->tracks) {
        ++trackFlags[{track.type, track.flags}];
        for (const auto& cue : track.cues) {
            ++cueFlags[{track.type, cue.flags}];
            if (track.type == kTrackTypeFloatTriples && cue.payloadSize == kFloatTriplesPayloadSize) {
                const auto data = resource.data();
                for (int channel = 0; channel < kFloatTripleCount; ++channel)
                    ++channelTypes[{unsigned(channel),
                                    Gear::readU32(data.data() + cue.payload + channel * kFloatTripleSize)}];
            }
        }
    }

    for (auto [item, count] : trackFlags)
        std::cout << "track type " << item.first << " flags " << std::hex << item.second << std::dec << " count "
                  << count << '\n';
    for (auto [item, count] : cueFlags)
        std::cout << "cue type " << item.first << " flags " << std::hex << item.second << std::dec << " count " << count
                  << '\n';
    for (auto [item, count] : channelTypes)
        std::cout << "rotation channel " << item.first << " type " << item.second << " count " << count << '\n';
}

void eventHex(const LyN::BigFile::Library& library, std::string_view name, int typeFilter = -1) {
    const u32 key = library.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto listBytes = library.read(key);
    if (!listBytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));

    const LyN::Resource::Resource resource(std::move(*listBytes));
    const auto timeline = LyN::Events::parseEventTimeline(resource);
    if (!timeline) throw std::runtime_error("TRE list has an unsupported serializer");

    const auto data = resource.data();
    for (size_t i = 0; i < timeline->tracks.size(); ++i) {
        const auto& track = timeline->tracks[i];

        // Without a type filter the dump is the OLI and the CHUK stock tracks (types 21 and 22)
        if (typeFilter < 0 ? (track.type != kTrackTypeOli && track.type != kTrackTypeChukStock)
                           : (track.type != u8(typeFilter)))
            continue;

        auto print = [](std::span<const u8> bytes) {
            for (u8 byteValue : bytes)
                std::cout << std::hex << std::setw(2) << std::setfill('0') << unsigned(byteValue);
            std::cout << std::dec;
        };

        std::cout << name << " track " << i << " type " << unsigned(track.type) << " metadata ";
        print(data.subspan(track.metadata, track.metadataSize));
        std::cout << '\n';

        for (size_t j = 0; j < track.cues.size(); ++j) {
            std::cout << "  cue " << j << " frame " << track.cues[j].frame << " flags " << std::hex
                      << track.cues[j].flags << std::dec << " ";
            print(data.subspan(track.cues[j].payload, track.cues[j].payloadSize));
            std::cout << '\n';
        }
    }
}

// The full-screen worker's frames (0x6AF890) at a host clock: 1/60 s steps, one late update of
// half a second (frames skipped), then 1/60 s steps until the last frame's time ends the clip
// 0x842CB0 on synthetic keys (no shipped snapshot cue has m_snapFlags 0x10 or 0x20): two keyed
// cues and the terminal one, their sources scale 2 at the origin and scale 4 turned a quarter about
// Z at x = 10, ten frames apart. With 0x20 halfway the position, rotation and scale go half way
// (x 5, 45 degrees, scale 3); without it the second cue's flag 0x10 copies its scale (4), and a cue
// without 0x10 keeps the bound object's (1).
void snapshotCheck() {
    // A source matrix: `scale` and a turn of `quarterTurns` quarters about Z, at `position`
    auto makeSource = [](f32 scale, f32 quarterTurns, Gear::Vec3 position) {
        const f32 angle = quarterTurns * kQuarterTurnRadians;
        Gear::Mat4 matrix;
        matrix.at(0, 0) = std::cos(angle) * scale;
        matrix.at(1, 0) = std::sin(angle) * scale;
        matrix.at(0, 1) = -std::sin(angle) * scale;
        matrix.at(1, 1) = std::cos(angle) * scale;
        matrix.at(2, 2) = scale;
        matrix.at(0, 3) = position.x;
        matrix.at(1, 3) = position.y;
        matrix.at(2, 3) = position.z;

        return matrix;
    };

    const Gear::Mat4 sources[2] = {makeSource(2, 0, {0, 0, 0}), makeSource(4, 1, {10, 0, 0})};

    // The cues: keyed, frame, m_snapFlags, no offset transform; the third is the terminal cue
    std::vector<LyN::Events::SnapshotCue> cues(3);
    cues[0] = {true, 0, kSnapPosition | kSnapRotation | kSnapScale | kSnapInterpolate, std::nullopt};
    cues[1] = {true, 10, kSnapPosition | kSnapRotation | kSnapScale, std::nullopt};
    cues[2] = {false, 20, 0, std::nullopt};

    const LyN::Events::SnapshotSource resolve = [&](size_t cue) -> std::optional<Gear::Mat4> {
        if (cue < 2) return sources[cue];
        return std::nullopt;
    };

    // The bound object: scale 1 at (5, 5, 5)
    Gear::Mat4 target;
    target.at(0, 3) = 5;
    target.at(1, 3) = 5;
    target.at(2, 3) = 5;

    auto describe = [](const std::optional<LyN::Math::TrMatrix>& transform, f32& scale, f32& degrees,
                       Gear::Vec3& position) {
        if (!transform) return false;

        const Gear::Mat4 matrix = LyN::Events::snapshotMatrix(*transform);
        scale = std::sqrt(matrix.at(0, 0) * matrix.at(0, 0) + matrix.at(1, 0) * matrix.at(1, 0) +
                          matrix.at(2, 0) * matrix.at(2, 0));
        degrees = std::atan2(matrix.at(1, 0), matrix.at(0, 0)) * kDegreesPerRadian;
        position = {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};

        return true;
    };

    f32 halfScale = 0;
    f32 halfAngle = 0;
    f32 copyScale = 0;
    f32 copyAngle = 0;
    f32 keptScale = 0;
    f32 keptAngle = 0;
    Gear::Vec3 halfAt;
    Gear::Vec3 copyAt;
    Gear::Vec3 keptAt;

    // Halfway between the first two keys (cue time 0.5 of the cue, interpolating)
    const bool half = describe(LyN::Events::snapshotTransform(cues, resolve, 0, target, 0.1f, 0.5f, true), halfScale,
                               halfAngle, halfAt);

    // At the second key, whose flag 0x10 copies its source's scale
    const bool copy = describe(LyN::Events::snapshotTransform(cues, resolve, 1, target, 0.1f, 0.0f, true), copyScale,
                               copyAngle, copyAt);

    // The same key without flag 0x10 keeps the bound object's scale
    cues[1].flags = kSnapPosition | kSnapRotation;
    const bool kept = describe(LyN::Events::snapshotTransform(cues, resolve, 1, target, 0.1f, 0.0f, true), keptScale,
                               keptAngle, keptAt);

    std::cout << std::fixed << std::setprecision(4) << "snapshot between keys: position " << halfAt.x << ' ' << halfAt.y
              << ' ' << halfAt.z << ", angle " << halfAngle << ", scale " << halfScale << '\n'
              << "snapshot scale copied: position " << copyAt.x << ' ' << copyAt.y << ' ' << copyAt.z << ", angle "
              << copyAngle << ", scale " << copyScale << '\n'
              << "snapshot scale kept: angle " << keptAngle << ", scale " << keptScale << '\n';

    auto near = [](f32 value, f32 expected) { return std::fabs(value - expected) < kSnapshotTolerance; };

    // The expected values are in the comment above: half way (x 5, y 0, 45 degrees, scale 3), the copied scale
    // (x 10, 90 degrees, scale 4) and the kept one (90 degrees, scale 1)
    if (!half || !near(halfAt.x, 5) || !near(halfAt.y, 0) || !near(halfAngle, 45) || !near(halfScale, 3) || !copy ||
        !near(copyAt.x, 10) || !near(copyAngle, 90) || !near(copyScale, 4) || !kept || !near(keptAngle, 90) ||
        !near(keptScale, 1))
        throw std::runtime_error("EVE snapshot check failed");
}

void workerCheck(const LyN::BigFile::Library& library, std::string_view name) {
    const u32 key = library.keyByName(name);
    if (!key) throw std::runtime_error("clip not found: " + std::string(name));

    LyN::Bink::Player player(library, key, nullptr, kPlayFlagWillLoop);
    std::cout << name << " update 0 frame " << player.frameNumber() << " willLoop " << player.willLoop() << '\n';

    for (int update = 1; update <= kMaxWorkerUpdates && !player.finished(); ++update) {
        const bool changed = player.update(update == kLateUpdate ? kLateUpdateSeconds : kHostStepSeconds);
        if (update <= kFirstPrintedUpdates || (update >= kLateUpdate - 1 && update <= kLateUpdate + 1) ||
            player.finished())
            std::cout << name << " update " << update << " frame " << player.frameNumber() << " changed " << changed
                      << " skipped " << player.skipped() << " time " << std::fixed << std::setprecision(4)
                      << player.time() << std::defaultfloat << (player.finished() ? " finished" : "") << '\n';
    }

    if (!player.finished()) throw std::runtime_error("clip did not finish");
}

void startupCheck(const LyN::BigFile::Library& library) {
    LyN::BootEnvironment::BootSequence startup(library);

    // 0xD920F0's entries by what they show
    auto entryName = [](size_t entry) {
        constexpr const char* names[] = {"", "Ubisoft", "SteelSeries", "LaunchImage", "Done"};
        return entry < std::size(names) ? names[entry] : "?";
    };

    auto lastEntry = startup.entry();
    std::cout << "startup " << entryName(lastEntry) << '\n';

    for (int frame = 0; frame < kMaxStartupFrames && !startup.done(); ++frame) {
        startup.update(kHostStepSeconds);
        if (startup.entry() != lastEntry) {
            lastEntry = startup.entry();
            std::cout << "startup " << entryName(lastEntry) << " at " << (frame + 1) << " frames";
            if (startup.imageKey()) std::cout << " texture " << std::hex << startup.imageKey() << std::dec;
            std::cout << '\n';
        }
    }

    if (!startup.done()) throw std::runtime_error("startup did not reach the handoff");
}

void eventPlaybackCheck(const LyN::BigFile::Library& library, const std::filesystem::path& dataDir,
                        std::string_view name, bool positions = false) {
    const u32 key = library.keyByName(std::string(name) + ".obj");
    if (!key) throw std::runtime_error("event object not found: " + std::string(name));

    LyN::AiNative::ClassRegistrator classes;
    LyN::World::Objects world(library, classes);
    LyN::Sound::System sound(library, dataDir, false);

    world.setEventSound(&sound);
    LyN::Objects::GameObject* object = world.load(key);
    if (!object) throw std::runtime_error("event object failed to load");

    auto* event = dynamic_cast<LyN::Events::EventModifier*>(object->modifier(LyN::Objects::kComponentEvents, 0));
    if (!event) throw std::runtime_error("event object has no EVE component");

    event->playAll();
    for (int frame = 0; frame < kPlaybackFrames; ++frame) {
        event->advance(kFrameSeconds);
        sound.update(kFrameSeconds);

        // The frame's audio pulled (discarded): the sound tracks follow the playback position (SA-020)
        // (one frame of stereo samples: two floats per sample)
        std::vector<f32> pcm(size_t(sound.outputRate() / kFramesPerSecond) * 2);
        sound.render(pcm.data(), u32(pcm.size() / 2));
    }

    for (const auto& video : event->videoFrames())
        std::cout << name << " video " << library.nameOf(video.textureKey) << " full " << video.fullScreen
                  << " display " << video.display << " frame " << (video.frame ? video.frame->time : -1.0) << " hash "
                  << std::hex << (video.frame ? frameHash(*video.frame) : 0) << std::dec << '\n';
    std::cout << name << " sound instances " << sound.instanceCount() << '\n';

    // Where each sound track's sounds play: at the track's object (0x839CD0 -> slib::ai vt+0x90),
    // the event's own for an unbound track
    if (positions) {
        const Gear::Vec3 objectAt = object->posGet();
        std::cout << std::fixed << std::setprecision(2) << name << " object at " << objectAt.x << " " << objectAt.y
                  << " " << objectAt.z << '\n';

        for (const LyN::Events::EventSoundTrack& track : event->component().sounds)
            for (const LyN::Events::EventSoundCue& cue : track.cues)
                for (LyN::Sound::System::InstanceId id : sound.instances(cue.resourceKey)) {
                    std::cout << name << " track " << track.trackIndex << " sound " << library.nameOf(cue.resourceKey);
                    if (const auto soundAt = sound.positionOf(id))
                        std::cout << " at " << soundAt->x << " " << soundAt->y << " " << soundAt->z << '\n';
                    else
                        std::cout << " not positioned\n";
                }

        std::cout << std::defaultfloat;
    }
}

// Plays an event object from frame 0 at 60 Hz and prints its bound objects at each listed frame
// ("N" or "N,M,..." ascending).
void cinaPlaybackCheck(const LyN::BigFile::Library& library, const std::filesystem::path& dataDir,
                       std::string_view name, std::string_view frameList, bool skeletons = false, bool sounds = false,
                       std::string_view paramsWorld = {}, int audioDelay = -1) {
    // audioDelay >= 0 (--event-sound-clock-check): the mixer is not pulled for that many frames, as when the audio device
    // starts late, and each listed frame reports the event's sound clock (SA-020: the tracks follow the sound's playback)

    // The listed frames: "N" or "N,M,..."
    std::vector<int> samples;
    for (size_t at = 0; at <= frameList.size();) {
        const size_t comma = std::min(frameList.find(',', at), frameList.size());
        samples.push_back(std::stoi(std::string(frameList.substr(at, comma - at))));
        at = comma + 1;
    }

    const u32 key = library.keyByName(std::string(name) + ".obj");
    if (!key) throw std::runtime_error("event object not found: " + std::string(name));

    LyN::AiNative::ClassRegistrator classes;
    std::unique_ptr<LyN::Sound::System> sound;
    if (sounds) sound = std::make_unique<LyN::Sound::System>(library, dataDir, false);

    LyN::World::Objects world(library, classes);
    if (sound) world.setEventSound(sound.get());
    if (!paramsWorld.empty()) world.loadWorldModifiers(library.keyByName(std::string(paramsWorld)), true, true);

    LyN::Objects::GameObject* object = world.load(key);
    if (!object) throw std::runtime_error("event object failed to load");

    auto* event = dynamic_cast<LyN::Events::EventModifier*>(object->modifier(LyN::Objects::kComponentEvents, 0));
    if (!event) throw std::runtime_error("event object has no EVE component");

    for (const auto& binding : event->component().bindings)
        if (binding.type == kBindingTypeLevelObject && binding.key) world.load(binding.key);

    event->playAll();
    int frame = 0;
    for (const int sampleFrame : samples) {
        for (; frame < sampleFrame; ++frame) {
            event->advance(kFrameSeconds);
            if (sound) {
                sound->update(kFrameSeconds);

                // The frame's audio pulled from the mixer (discarded): the sound tracks follow the playback position (SA-020)
                std::vector<f32> pcm(size_t(sound->outputRate() / kFramesPerSecond) * 2);
                if (audioDelay < 0 || frame >= audioDelay) sound->render(pcm.data(), u32(pcm.size() / 2));
            }
        }

        // --event-param-check: the render parameters each track of the list sets, once each
        if (!paramsWorld.empty()) {
            std::unordered_set<u32> shown;
            for (size_t i = 0; i < event->component().timeline.tracks.size(); ++i) {
                auto* params = dynamic_cast<LyN::RenderParams::Modifier*>(event->linkedModifier(i));
                if (!params || !shown.insert(params->fileKey()).second) continue;

                const auto& post = params->settings().post;
                std::cout << name << " frame " << sampleFrame << " params " << library.nameOf(params->fileKey())
                          << " applied " << params->applied() << " vignette " << post.vignetteCenter << " dof "
                          << post.dofBlurSpread << " zoom " << post.zoomBlur[2] << '\n';
            }

            continue;
        }

        if (sound)
            std::cout << name << " frame " << sampleFrame << " sound instances " << sound->instanceCount() << '\n';

        if (sound && audioDelay >= 0) {
            // The sound track the others follow, its position, and where each track is, in seconds
            const auto& transport = event->transport();
            std::cout << name << " frame " << sampleFrame << " clock " << std::fixed << std::setprecision(3)
                      << transport.clock() << " sound track "
                      << (transport.soundTrack() ? int(*transport.soundTrack()) : -1) << " positions";
            for (size_t i = 0; i < transport.size(); ++i)
                if (transport.running(i) && !event->component().timeline.tracks[i].cues.empty())
                    std::cout << ' ' << i << '=' << transport.position(i);
            std::cout << '\n';
        }

        if (sounds && !skeletons) continue;

        for (const auto& binding : event->component().bindings) {
            LyN::Objects::GameObject* target = world.loadedObject(binding.key);
            if (!target) continue;

            const Gear::Mat4& matrix = target->matrix;
            std::cout << name << " frame " << sampleFrame << " " << library.nameOf(binding.key) << " position "
                      << std::fixed << std::setprecision(4) << matrix.at(0, 3) << ' ' << matrix.at(1, 3) << ' '
                      << matrix.at(2, 3) << " axes " << matrix.at(0, 0) << ' ' << matrix.at(1, 0) << ' '
                      << matrix.at(2, 0) << ' ' << matrix.at(0, 1) << ' ' << matrix.at(1, 1) << ' ' << matrix.at(2, 1)
                      << '\n';

            if (skeletons) {
                auto* skeletonModifier =
                    dynamic_cast<LyN::Skeleton::Modifier*>(target->modifier(LyN::Skeleton::kComponent, 0));
                if (!skeletonModifier || skeletonModifier->skeleton().bones().empty()) continue;

                const size_t sample = std::min<size_t>(kSampledBoneLimit, skeletonModifier->owners().size() - 1);
                const auto& owner = skeletonModifier->owners()[sample];
                std::cout << "  skeleton " << library.nameOf(binding.key) << " posed " << skeletonModifier->posed()
                          << " bone " << std::hex << skeletonModifier->skeleton().bones()[sample].hash << std::dec
                          << " root " << owner.at(0, 3) << ' ' << owner.at(1, 3) << ' ' << owner.at(2, 3) << " axes "
                          << owner.at(0, 0) << ' ' << owner.at(1, 0) << ' ' << owner.at(2, 0) << '\n';
            }
        }
    }
}

// The root motion of the type-17 animation cues whose spec flags have bit 4 (0x841F30: the animation's magic box
// moves the bound object). The evacuation film's zombies are placed at the walk's start by a held position cue and
// walk to the spot their object was authored at: the object is sampled at frame 1 (authored), at `from` (the walk's
// start) and at `to` (the walk's end). A walker must have moved, and ended where it was authored.
void eventWalkCheck(const LyN::BigFile::Library& library, std::string_view name, int walkStartFrame, int walkEndFrame) {
    const u32 key = library.keyByName(std::string(name) + ".obj");
    if (!key) throw std::runtime_error("event object not found: " + std::string(name));

    LyN::AiNative::ClassRegistrator classes;
    LyN::World::Objects world(library, classes);
    LyN::Objects::GameObject* object = world.load(key);

    if (!object) throw std::runtime_error("event object failed to load");

    auto* event = dynamic_cast<LyN::Events::EventModifier*>(object->modifier(LyN::Objects::kComponentEvents, 0));
    if (!event) throw std::runtime_error("event object has no EVE component");

    for (const auto& binding : event->component().bindings)
        if (binding.type == kBindingTypeLevelObject && binding.key) world.load(binding.key);

    const auto& file = event->component();
    const auto data = file.trackList.data();
    std::map<u16, std::string> walkers;  // the bound ids whose type-17 tracks have a root-motion cue

    for (const auto& track : file.timeline.tracks) {
        if (track.type != kTrackTypeAnimation) continue;

        for (const auto& cue : track.cues)
            if (!(cue.flags & kCueFlagInactive) && cue.payloadSize == kAnimationPayloadSize &&
                (Gear::readU16(data.data() + cue.payload) & kSpecFlagRootMotion) &&
                file.trackList.keyAt(cue.payload + kAnimationKeyOffset,
                                     Gear::readU32(data.data() + cue.payload + kAnimationKeyOffset)))
                walkers[track.objectIndex] = {};
    }

    for (const auto& binding : file.bindings)
        if (walkers.count(binding.id)) walkers[binding.id] = library.nameOf(binding.key);

    auto where = [&](u16 id) {
        for (const auto& binding : file.bindings)
            if (binding.id == id)
                if (LyN::Objects::GameObject* target = world.loadedObject(binding.key)) return target->posGet();
        throw std::runtime_error("walker not loaded");
    };

    event->playAll();
    std::map<u16, Gear::Vec3> authored;
    std::map<u16, Gear::Vec3> start;
    std::map<u16, Gear::Vec3> end;
    int frame = 0;

    // The three samples, in order: the authored spot (frame 1), the walk's start and its end
    for (const auto& [markFrame, into] :
         {std::pair{kWalkAuthoredFrame, &authored}, std::pair{walkStartFrame, &start}, std::pair{walkEndFrame, &end}}) {
        for (; frame < markFrame; ++frame) event->advance(kFrameSeconds);
        for (const auto& [id, walker] : walkers) (*into)[id] = where(id);
    }

    auto distance = [](const Gear::Vec3& first, const Gear::Vec3& second) {
        return std::sqrt((first.x - second.x) * (first.x - second.x) + (first.y - second.y) * (first.y - second.y) +
                         (first.z - second.z) * (first.z - second.z));
    };

    size_t moved = 0;
    std::cout << std::fixed << std::setprecision(1);
    for (const auto& [id, walker] : walkers) {
        const f32 walked = distance(start[id], end[id]);
        const f32 offSpot = distance(authored[id], end[id]);
        std::cout << name << " walker " << walker << " walked " << walked << " m, ends "
                  << (offSpot < kWalkEndTolerance ? "on" : "off") << " its authored spot\n";

        if (walked > kWalkMinimumDistance) ++moved;
        if (walked > kWalkMinimumDistance && offSpot >= kWalkEndTolerance)
            throw std::runtime_error(walker + " ends " + std::to_string(offSpot) + " m from its authored spot");
    }

    if (moved < kMinimumWalkersMoved)
        throw std::runtime_error("only " + std::to_string(moved) + " of the walkers moved");
    std::cout << name << " walkers moved " << moved << " of " << walkers.size() << '\n';
}

void eventBindings(const LyN::BigFile::Library& library, std::string_view name) {
    const u32 key = library.keyByName(std::string(name) + ".eve");
    if (!key) throw std::runtime_error("event component not found: " + std::string(name));

    const auto event = LyN::Events::EventModifier::load(library, key, 0);
    for (const auto& binding : event->component().bindings) {
        std::cout << "binding " << binding.id << " type " << binding.type << " " << library.nameOf(binding.key);
        if (auto objectBytes = library.read(binding.key)) {
            const LyN::Resource::Resource resource(std::move(*objectBytes));
            if (resource.tag() == "OBJ_") {
                const auto object = LyN::Objects::parse(resource);
                std::cout << " transformFlags " << std::hex << object.transform.flags << std::dec;

                const auto kits = object.components(LyN::Sound::kComponentSoundKit);
                std::cout << " soundKits " << kits.size();
                for (const auto* kit : kits) std::cout << ' ' << library.nameOf(kit->key);
            }
        }

        std::cout << '\n';
    }

    for (size_t i = 0; i < event->component().timeline.tracks.size(); ++i) {
        const auto& track = event->component().timeline.tracks[i];

        // The tracks the evacuation film and the shipped lists use: their header words
        if (track.type == kTrackTypeNestedEvent || track.type == kTrackTypeCamera ||
            track.type == kTrackTypeFloatTriples || track.type == kTrackTypePosition ||
            track.type == kTrackTypeAnimation || track.type == kTrackTypeVector7 || track.type == kTrackTypeChukStock)
            std::cout << "track " << i << " type " << unsigned(track.type) << " object " << track.objectIndex
                      << " flags " << std::hex << track.flags << " modifier " << track.modifier << " param "
                      << track.param1 << std::dec << " cues " << track.cues.size() << '\n';

        if (track.type == kTrackTypeAnimation) {
            const LyN::Resource::Resource& trackListResource = event->component().trackList;
            const auto data = trackListResource.data();
            for (size_t j = 0; j < track.cues.size(); ++j) {
                const auto& cue = track.cues[j];
                if (cue.payloadSize != kAnimationPayloadSize) throw std::runtime_error("unexpected type-17 cue width");

                const size_t payloadStart = cue.payload;
                const u32 storedKey = Gear::readU32(data.data() + payloadStart + kAnimationKeyOffset);
                const u32 animation = trackListResource.keyAt(payloadStart + kAnimationKeyOffset, storedKey);

                std::cout << "  animation cue " << j << " frame " << cue.frame << " flags " << std::hex << cue.flags
                          << std::dec << " specFlags " << Gear::readU16(data.data() + payloadStart + kSpecFlagsOffset)
                          << " blend " << Gear::readU16(data.data() + payloadStart + kBlendFramesOffset) << " track "
                          << library.nameOf(animation) << " delay "
                          << Gear::readU16(data.data() + payloadStart + kPreviousElapsedFramesOffset) << " start "
                          << Gear::readU16(data.data() + payloadStart + kStartFrameOffset) << " frequency "
                          << Gear::readF32(data.data() + payloadStart + kFrequencyOffset);

                if (animation) {
                    auto animationBytes = library.read(animation);
                    if (!animationBytes) throw std::runtime_error("type-17 animation resource absent");

                    const auto animationList = LyN::EdgeAnimation::AnimationTrackList::load(
                        LyN::Resource::Resource(std::move(*animationBytes)));
                    std::cout << " trlFlags " << std::hex << animationList.flags() << std::dec << " trlFrameDelay "
                              << animationList.frameDelay() << " trlDuration " << animationList.duration();

                    size_t signals = 0;
                    for (const auto& group : animationList.signalLists()) signals += group.signals.size();
                    std::cout << " signalLists " << animationList.signalLists().size() << " signals " << signals;
                }

                std::cout << '\n';
            }
        }
    }
}

void animationSignals(const LyN::BigFile::Library& library, std::string_view name) {
    const u32 key = library.keyByName(name);
    if (!key) throw std::runtime_error("track list not found: " + std::string(name));
    auto listBytes = library.read(key);
    if (!listBytes) throw std::runtime_error("track list unreadable: " + std::string(name));

    const auto list = LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*listBytes)));
    for (const auto& group : list.signalLists())
        for (const auto& signal : group.signals)
            std::cout << name << " list " << group.id << " time " << signal.time << " length " << signal.length
                      << " flags " << std::hex << signal.flags << std::dec << " type " << signal.type << " id "
                      << signal.id << " bank " << signal.soundBank << " item " << signal.soundId << " channel "
                      << signal.channel << '\n';
}

void audioAudit(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seen;
    for (const auto& archive : library.archives())
        for (const auto& entry : archive->entries()) {
            if (entry.name.size() < 4 || entry.name.substr(entry.name.size() - 4) != ".bik" ||
                !seen.insert(entry.key).second)
                continue;

            auto clipBytes = library.read(entry.key);
            if (!clipBytes) throw std::runtime_error("Bink clip unreadable");

            const LyN::Bink::Stream stream(std::move(*clipBytes));
            std::cout << entry.name << " tracks " << stream.audioTrackCount() << " first " << stream.audioSampleRate()
                      << " Hz " << stream.audioChannels() << " channels\n";
        }

    if (seen.size() != kExpectedBinkClips) throw std::runtime_error("expected 20 Bink clips");
}

void transportCheck(const LyN::BigFile::Library& library, std::string_view name) {
    const u32 key = library.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto listBytes = library.read(key);
    if (!listBytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));

    const LyN::Resource::Resource resource(std::move(*listBytes));
    const auto timeline = LyN::Events::parseEventTimeline(resource);
    if (!timeline) throw std::runtime_error("TRE list has an unsupported serializer");

    LyN::Events::EventTransport transport(*timeline);
    transport.playAll();

    // What the transport did on one track: the frames of its first and last application and of its stop
    struct Observation {
        int first = -1;
        int last = -1;
        int stop = -1;
        u32 applications = 0;
    };

    std::vector<Observation> seen(timeline->tracks.size());
    for (int frame = 0; frame < kMaxTransportFrames; ++frame) {
        transport.update(
            kFrameSeconds,
            [&](size_t track, size_t, f32) {
                auto& observation = seen[track];
                if (observation.first < 0) observation.first = frame;
                observation.last = frame;
                ++observation.applications;
            },
            [&](size_t track) { seen[track].stop = frame; });

        bool active = false;
        for (size_t i = 0; i < transport.size(); ++i) active |= transport.running(i);
        if (!active) break;
        if (frame == kMaxTransportFrames - 1) throw std::runtime_error("TRE list did not finish in 20000 frames");
    }

    for (size_t i = 0; i < seen.size(); ++i)
        std::cout << name << " track " << i << " type " << unsigned(timeline->tracks[i].type) << " first "
                  << seen[i].first << " last " << seen[i].last << " stop " << seen[i].stop << " applications "
                  << seen[i].applications << '\n';
}

// The transport slaved to a sound clock that is not the frame time (SA-020, 0x770B90 / 0x770770 / 0x6FF170): the list's first
// sound track is given the playback position of a sound that loops every `loop` seconds, as the sound track's apply does with
// a looping wave (0x839CD0 -> 0x5CA3F0; its first 0.1 s skipped), and every other track follows it: at the loop's end it is walked back
// (a negative step of 0x791060), so each of its cues is applied again
void transportSoundCheck(const LyN::BigFile::Library& library, std::string_view name, float loopSeconds) {
    const u32 key = library.keyByName(name);
    if (!key) throw std::runtime_error("TRE list not found: " + std::string(name));
    auto listBytes = library.read(key);
    if (!listBytes) throw std::runtime_error("TRE list unreadable: " + std::string(name));

    const LyN::Resource::Resource resource(std::move(*listBytes));
    const auto timeline = LyN::Events::parseEventTimeline(resource);
    if (!timeline) throw std::runtime_error("TRE list has an unsupported serializer");

    LyN::Events::EventTransport transport(*timeline);
    transport.playAll();

    std::vector<u32> applications(timeline->tracks.size());
    int frame = 0;
    const float dt = 1.0f / 60.0f;

    for (; frame < kSoundCheckFrames; ++frame) {
        transport.update(
            dt,
            [&](size_t track, size_t, f32) {
                ++applications[track];
                if (timeline->tracks[track].type == kTrackTypeSound)  // the sound track's apply: the playback position
                    transport.stateMutable(track).cueTime =
                        kSoundStartSkip + std::fmod(float(frame + 1) * dt, loopSeconds);
            },
            [](size_t) {});

        // The report: the frames (1-based) around the loop's first and second ends and the last frame
        if (frame == kSoundProbeFirst - 1 || frame == kSoundProbeFirst || frame == kSoundProbeFirst + 1 ||
            frame == kSoundProbeSecond - 1 || frame == kSoundProbeSecond || frame == kSoundProbeSecond + 1 ||
            frame == kSoundCheckFrames - 1) {
            std::cout << name << " frame " << frame + 1 << " clock " << std::fixed << std::setprecision(3)
                      << transport.clock() << " sound track "
                      << (transport.soundTrack() ? int(*transport.soundTrack()) : -1) << " positions";
            for (size_t i = 0; i < transport.size() && i < kMaxPrintedTracks; ++i)
                if (transport.running(i) && !timeline->tracks[i].cues.empty())
                    std::cout << ' ' << i << '=' << transport.position(i);
            std::cout << '\n';
        }
    }

    for (size_t i = 0; i < applications.size() && i < kMaxPrintedTracks; ++i)
        std::cout << name << " track " << i << " type " << unsigned(timeline->tracks[i].type) << " applications "
                  << applications[i] << '\n';
}

void eventListsCheck(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seen;
    size_t checked = 0;
    for (const auto& archive : library.archives()) {
        for (const auto& entry : archive->entries()) {
            if (!seen.insert(entry.key).second || entry.name.size() < 4 ||
                entry.name.substr(entry.name.size() - 4) != ".tre")
                continue;

            auto listBytes = library.read(entry.key);
            if (!listBytes) continue;

            const LyN::Resource::Resource resource(std::move(*listBytes));
            if (resource.tag() != "TRE_") continue;

            bool hasVideo = false;
            for (const auto& ref : resource.refs()) {
                const std::string referenceName = library.nameOf(ref.key);
                if (referenceName.size() >= 4 && referenceName.substr(referenceName.size() - 4) == ".bik") {
                    hasVideo = true;
                    break;
                }
            }

            if (!hasVideo) continue;

            const auto timeline = LyN::Events::parseEventTimeline(resource);
            if (!timeline) throw std::runtime_error(entry.name + ": sequential event decoding failed");

            const auto videos = LyN::Events::parseEventVideoTracks(resource, library);
            if (videos.empty()) throw std::runtime_error(entry.name + ": sequential event decoding failed");

            const auto sounds = LyN::Events::parseEventSoundTracks(resource, library);
            const auto scripts = LyN::Events::parseEventScriptTracks(resource);
            size_t cues = 0;

            for (const auto& track : timeline->tracks) cues += track.cues.size();
            std::cout << entry.name << " tracks " << timeline->tracks.size() << " cues " << cues << " video "
                      << videos.size() << " sound " << sounds.size() << " script " << scripts.size() << '\n';
            ++checked;
        }
    }

    if (checked != kExpectedBinkEventLists) throw std::runtime_error("expected 19 shipped Bink event lists");
}

void eventPlayAllCheck(const LyN::BigFile::Library& library, const std::filesystem::path& dataDir) {
    // The EXE's 0x70C200 / 0x770770 timeline path, exercised for every
    // shipped list that references Bink. The 60-frame pass reaches the
    // frame-zero sound/video starts and their bound objects.
    std::unordered_set<u32> seen;
    size_t checked = 0;
    for (const auto& archive : library.archives())
        for (const auto& entry : archive->entries()) {
            if (!seen.insert(entry.key).second || entry.name.size() < 4 ||
                entry.name.substr(entry.name.size() - 4) != ".tre")
                continue;

            auto listBytes = library.read(entry.key);
            if (!listBytes) continue;

            const LyN::Resource::Resource resource(std::move(*listBytes));
            if (resource.tag() != "TRE_") continue;

            bool hasVideo = false;
            for (const auto& ref : resource.refs()) {
                const std::string referenceName = library.nameOf(ref.key);
                if (referenceName.size() >= 4 && referenceName.substr(referenceName.size() - 4) == ".bik") {
                    hasVideo = true;
                    break;
                }
            }

            if (!hasVideo) continue;

            eventPlaybackCheck(library, dataDir, entry.name.substr(0, entry.name.size() - 4));
            ++checked;
        }

    if (checked != kExpectedBinkEventLists) throw std::runtime_error("expected 19 shipped Bink event lists");
}

void cinaListsCheck(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seen;
    size_t checked = 0;
    std::map<unsigned, size_t> types;
    std::map<unsigned, size_t> cueFlags;
    std::map<unsigned, size_t> trackFlags;
    std::map<unsigned, size_t> listFlags;
    std::map<unsigned, size_t> cameraTypes;

    // The payload size a transform cue (types 2 to 4) must have
    auto transformPayloadSize = [](u8 type) -> unsigned {
        if (type == kTrackTypePosition) return kPositionPayloadSize;
        if (type == kTrackTypeQuaternion) return kQuaternionPayloadSize;
        return kScalePayloadSize;
    };

    for (const auto& archive : library.archives()) {
        for (const auto& entry : archive->entries()) {
            if (!seen.insert(entry.key).second || entry.name.size() < 5 ||
                entry.name.substr(entry.name.size() - 5) != ".cina")
                continue;

            auto listBytes = library.read(entry.key);
            if (!listBytes) throw std::runtime_error(entry.name + ": sequential CINA decoding failed");

            const LyN::Resource::Resource resource(std::move(*listBytes));
            const auto timeline = LyN::Events::parseEventTimeline(resource);
            if (!timeline) throw std::runtime_error(entry.name + ": sequential CINA decoding failed");

            ++listFlags[timeline->flags];
            for (const auto& track : timeline->tracks) {
                ++types[track.type];
                ++trackFlags[track.flags];

                for (const auto& cue : track.cues) {
                    ++cueFlags[cue.flags];
                    if (track.type >= kTrackTypePosition && track.type <= kTrackTypeScale &&
                        cue.payloadSize != transformPayloadSize(track.type))
                        throw std::runtime_error(entry.name + ": transform cue has unexpected payload");

                    if (track.type == kTrackTypeCamera && cue.payloadSize >= kCameraMarkSize) {
                        const auto data = resource.data();
                        const u16 mark = Gear::readU16(data.data() + cue.payload);
                        const u16 cameraType =
                            mark == kCameraExtendedMark && cue.payloadSize >= kCameraExtendedSize
                                ? Gear::readU16(data.data() + cue.payload + kCameraExtendedTypeOffset)
                                : mark;

                        ++cameraTypes[cameraType];
                        if (cameraType == kCameraTypeOrder && !LyN::Events::eventCameraValue(resource, cue))
                            throw std::runtime_error(entry.name + ": unsupported camera order");
                    }
                }
            }

            ++checked;
        }
    }

    std::cout << "CINA lists decoded " << checked << '\n';
    for (const auto& [type, count] : types) std::cout << "  type " << type << " tracks " << count << '\n';
    for (const auto& [flag, count] : listFlags)
        std::cout << "  list flags " << std::hex << flag << std::dec << " lists " << count << '\n';
    for (const auto& [flag, count] : trackFlags)
        std::cout << "  track flags " << std::hex << flag << std::dec << " tracks " << count << '\n';
    for (const auto& [flag, count] : cueFlags)
        std::cout << "  cue flags " << std::hex << flag << std::dec << " cues " << count << '\n';
    for (const auto& [type, count] : cameraTypes) std::cout << "  camera type " << type << " cues " << count << '\n';
}

void cinaUsers(const LyN::BigFile::Library& library, std::string_view name) {
    const u32 key = library.keyByName(name);
    if (!key) throw std::runtime_error("CINA list not found: " + std::string(name));

    std::unordered_set<u32> seen;
    for (const auto& archive : library.archives())
        for (const auto& entry : archive->entries()) {
            if (!seen.insert(entry.key).second || entry.name.size() < 4 ||
                entry.name.substr(entry.name.size() - 4) != ".tre")
                continue;

            auto listBytes = library.read(entry.key);
            if (!listBytes) continue;

            const LyN::Resource::Resource resource(std::move(*listBytes));
            const auto timeline = LyN::Events::parseEventTimeline(resource);
            if (!timeline) continue;

            const auto data = resource.data();
            for (size_t trackIndex = 0; trackIndex < timeline->tracks.size(); ++trackIndex) {
                const auto& track = timeline->tracks[trackIndex];
                if (track.type != kTrackTypeNestedEvent) continue;

                for (size_t cueIndex = 0; cueIndex < track.cues.size(); ++cueIndex) {
                    const auto& cue = track.cues[cueIndex];
                    if (cue.payloadSize < kNestedEventKeySize) continue;
                    if (resource.keyAt(cue.payload, Gear::readU32(data.data() + cue.payload)) != key) continue;

                    std::cout << entry.name << " track " << trackIndex << " object " << track.objectIndex << " cue "
                              << cueIndex << " frame " << cue.frame << '\n';
                }
            }
        }
}

void eventComponentsCheck(const LyN::BigFile::Library& library, bool all) {
    std::unordered_set<u32> seen;
    size_t checked = 0;
    for (const auto& archive : library.archives()) {
        for (const auto& entry : archive->entries()) {
            if (!seen.insert(entry.key).second || entry.name.size() < 4 ||
                entry.name.substr(entry.name.size() - 4) != ".eve")
                continue;

            auto componentBytes = library.read(entry.key);
            if (!componentBytes) throw std::runtime_error(entry.name + ": unreadable component");

            const LyN::Resource::Resource event(std::move(*componentBytes));
            const auto at = event.data();
            if (event.tag() != "EVE" || at.size() < kMinimumEventComponentSize)
                throw std::runtime_error(entry.name + ": invalid component");

            const u32 key = event.keyAt(kEventListKeyOffset, Gear::readU32(at.data() + kEventListKeyOffset));
            auto trackBytes = library.read(key);
            if (!trackBytes) throw std::runtime_error(entry.name + ": absent TRE_ reference");

            const LyN::Resource::Resource list(std::move(*trackBytes));
            bool hasVideo = false;
            for (const auto& ref : list.refs()) {
                const std::string referenceName = library.nameOf(ref.key);
                if (referenceName.size() >= 4 && referenceName.substr(referenceName.size() - 4) == ".bik")
                    hasVideo = true;
            }

            if (!hasVideo && !all) continue;

            auto modifier = LyN::Events::EventModifier::load(library, entry.key, 0);
            std::cout << entry.name << " list " << library.nameOf(modifier->component().trackListKey) << " tracks "
                      << modifier->component().timeline.tracks.size() << '\n';
            ++checked;
        }
    }

    if (checked != (all ? kExpectedAllEventComponents : kExpectedBinkEventComponents))
        throw std::runtime_error(all ? "expected 250 shipped event components"
                                     : "expected 19 shipped Bink event components");
}

}  // namespace

int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < 2 || argc > 6) {
        std::cerr
            << "usage: zd_bink <Data folder> [clip.bik frame | --audio-audit | --tracks list.tre | --script-cues list.tre | --all-script-cues | --event-types list.tre | --event-audit list.tre | --event-hex list.tre [type] | --event-play-check event | --event-play-all-check | --cina-play-check event frames | --event-pose-check event frames | --event-sound-check event frames | --event-sound-clock-check event frames audio-delay-frames | --event-bindings event | --event-walk-check event from to | --event-param-check event world.wor frames | --animation-signals list.trl | --transport-check list.tre | --transport-sound-check list.tre loop-seconds | --event-lists-check | --cina-lists-check | --cina-users list.cina | --event-components-check | --all-event-components-check | --startup-check | --snapshot-check | --worker-check clip.bik]\n";
        return 2;
    }

    try {
        LyN::BigFile::Library library(argv[1]);

        // Each option is chosen by its argument count and its name: argv[1] is the Data folder, argv[2] the option
        if (argc == 3 && std::string_view(argv[2]) == "--event-lists-check") {
            eventListsCheck(library);
        } else if (argc == 3 && std::string_view(argv[2]) == "--event-play-all-check") {
            eventPlayAllCheck(library, argv[1]);
        } else if (argc == 3 && std::string_view(argv[2]) == "--cina-lists-check") {
            cinaListsCheck(library);
        } else if (argc == 4 && std::string_view(argv[2]) == "--cina-users") {
            cinaUsers(library, argv[3]);
        } else if (argc == 3 && std::string_view(argv[2]) == "--event-components-check") {
            eventComponentsCheck(library, false);
        } else if (argc == 3 && std::string_view(argv[2]) == "--all-event-components-check") {
            eventComponentsCheck(library, true);
        } else if (argc == 3 && std::string_view(argv[2]) == "--all-script-cues") {
            allScriptCues(library);
        } else if (argc == 3 && std::string_view(argv[2]) == "--audio-audit") {
            audioAudit(library);
        } else if (argc == 4 && std::string_view(argv[2]) == "--worker-check") {
            workerCheck(library, argv[3]);
        } else if (argc == 3 && std::string_view(argv[2]) == "--snapshot-check") {
            snapshotCheck();
        } else if (argc == 3 && std::string_view(argv[2]) == "--startup-check") {
            startupCheck(library);
        } else if (argc == 4 && std::string_view(argv[2]) == "--tracks") {
            listTracks(library, argv[3]);
        } else if (argc == 4 && std::string_view(argv[2]) == "--script-cues") {
            scriptCues(library, argv[3]);
        } else if ((argc == 4 || argc == 5) && std::string_view(argv[2]) == "--event-hex") {
            eventHex(library, argv[3], argc == 5 ? std::stoi(argv[4]) : -1);
        } else if (argc == 4 && std::string_view(argv[2]) == "--event-types") {
            eventTypes(library, argv[3]);
        } else if (argc == 4 && std::string_view(argv[2]) == "--event-audit") {
            eventAudit(library, argv[3]);
        } else if (argc == 4 && std::string_view(argv[2]) == "--event-play-check") {
            eventPlaybackCheck(library, argv[1], argv[3], true);
        } else if (argc == 5 && std::string_view(argv[2]) == "--cina-play-check") {
            cinaPlaybackCheck(library, argv[1], argv[3], argv[4]);
        } else if (argc == 5 && std::string_view(argv[2]) == "--event-pose-check") {
            cinaPlaybackCheck(library, argv[1], argv[3], argv[4], true);
        } else if (argc == 5 && std::string_view(argv[2]) == "--event-sound-check") {
            cinaPlaybackCheck(library, argv[1], argv[3], argv[4], false, true);
        } else if (argc == 6 && std::string_view(argv[2]) == "--event-sound-clock-check") {
            cinaPlaybackCheck(library, argv[1], argv[3], argv[4], false, true, {}, std::stoi(argv[5]));
        } else if (argc == 6 && std::string_view(argv[2]) == "--event-param-check") {
            cinaPlaybackCheck(library, argv[1], argv[3], argv[5], false, false, argv[4]);
        } else if (argc == 6 && std::string_view(argv[2]) == "--event-walk-check") {
            eventWalkCheck(library, argv[3], std::stoi(argv[4]), std::stoi(argv[5]));
        } else if (argc == 4 && std::string_view(argv[2]) == "--event-bindings") {
            eventBindings(library, argv[3]);
        } else if (argc == 4 && std::string_view(argv[2]) == "--animation-signals") {
            animationSignals(library, argv[3]);
        } else if (argc == 5 && std::string_view(argv[2]) == "--transport-sound-check") {
            transportSoundCheck(library, argv[3], std::stof(argv[4]));
        } else if (argc == 4 && std::string_view(argv[2]) == "--transport-check") {
            transportCheck(library, argv[3]);
        } else if (argc == 4) {
            check(library, argv[2], std::stoi(argv[3]));
        } else {
            // The default run: four shipped clips, the frame of each and the FNV hash its decoded planes must have
            struct Expected {
                const char* clip;
                int frame;
                uint64_t hash;
            };

            const Expected expected[] = {
                // clip, frame, hash
                {"LOGO_UBI_ZOMBIU.bik", 5, 0x95ff3a59861c0325ull},
                {"SR_Logo_1080p.PC.bik", 5, 0x81e48dcbf54b79d5ull},
                {"REBIRTH.PC.bik", 20, 0x303d0a8016c7bd4dull},
                {"MB_M01_BOB_Intro_CCTV_tex.PC.bik", 20, 0x7adc9e20992f55b9ull},
            };

            for (const auto& entry : expected)
                if (check(library, entry.clip, entry.frame) != entry.hash)
                    throw std::runtime_error(std::string(entry.clip) + ": decoded frame hash differs");
        }
    } catch (const std::exception& error) {
        std::cerr << "zd_bink: " << error.what() << "\n";
        return 1;
    }
}
