#pragma once

#include <array>
#include <vector>

#include "Gear/Math/Random.h"
#include "Gear/Types.h"
#include "Resource/ResourceContainer.h"
#include "Sound/SLib/Mixer/Volume.h"

// The sound set resource (.set, SLib type 3) and SLib's random draws.
//   FileDesc    one file slot's settings (delay, chance, volume, loop flag).
//   Volume3d    the 3D volume insert's distances and curves (insert type 6).
//   Insert      one effect of the set's chain (pitch, Doppler, fades, pan, 3D volume, filter, cone, user curves,
//               signal), with the type and flag constants.
//   SoundSet    a parsed set: the play mode, the volume, the files, the inserts, the aux sends; parseSet reads it,
//               inheritSet fills it from its parent.
//   weightedDraw, multiPlayerPick, startDelayDraw, volumeDraw, pitchDraw: the draws that read the shared random table.
// Was: Set.h, RandomDraws.h.
// Specified in docs/formats/sound.md.

namespace LyN::Sound {

// SLib resource types (the factory 0x5C2E10). In sound resources a reference with flags 1
// carries the type in its role. 4 is SLib_hole (0x5D6440), a silence of a duration: no file has
// one, SLib makes its own (System::playHole).
enum class SlibType : u32 { Set = 3, Hole = 4, SceneMix = 5, Micro = 6, MultiPlayer = 7, Wave = 10 };

// Per-file settings (tags 1 and 23): 6 x 4 bytes.
struct FileDesc {
    static constexpr u32 kFlagLoop = 2;  // u_Flags bit 1: the file loops

    f32 blankDuration = 0;  // f_BlankDuration: length of an empty slot, s
    f32 chance = 100;       // f_Chance: weight for the random modes, % for mode 4
    f32 delay = 0;          // f_Delay: start delay, s (0x5C9510)
    f32 deltaDelay = 0;     // f_DeltaDelay: +- random on the delay
    f32 volume = 0;         // f_Volume: dB, added as round(v * 100) mB (0x5C6EB0)
    u32 flags = 0;          // u_Flags: bit 1 loop; bits 0 and 2 probably resident / streamed

    bool loop() const { return (flags & kFlagLoop) != 0; }
};

// 3D volume insert (type 6, class at 0x5FBEE0; attenuation 0x5F3830). Per axis i: near,
// mid, far distances; the gain curve is 0 mB up to near, log10 from near to mid, linear
// from mid to far. See Sound/SLib/Mixer/Positioning.h.
struct Volume3d {
    u32 flags = 1;              // bit 0 spherical; bits 1..3 per-axis (box) falloff on that axis
    f32 range[3][3] = {};       // +0x20: [axis][near, mid, far]
    f32 boxSize = 0;            // +0x10
    f32 rolloff[3] = {};        // +0x50: log-region factor
    f32 slope[3] = {};          // +0x5C: gainMid / (far - mid)
    f32 gainMid[3] = {};        // +0x44: linear gain at mid
    u32 mask = 0;               // version >= 2
    u32 curves[3] = {};         // version >= 3: optional .crv per axis replacing the formula
};

// An insert (an effect in the set's chain; factory 0x5E1250). Only what playback uses is
// kept; the rest is parsed to stay in step.
struct Insert {
    u16 type = 0;
    u16 version = 0;
    u32 flags = 0;          // pan, 3D volume and user inserts
    u32 curveKey = 0;       // fade in / out, user and filter curves

    // Type 1, 0x5FCB10: base ratio, random upper/lower factors.
    f32 pitchRatio = 1, pitchMax = 1.02f, pitchMin = .98f;

    // Type 2, the Doppler insert (class 0x5F4350, loader 0x5FC450; defaults 1, 1, 10): the pitch factor's scale
    // (+0xC), its floor (+0x10) and ceiling (+0x14), a curve of the relative speed giving a volume in dB (+0x18) and a
    // curve of the radial relative speed giving the pitch factor itself (+0x1C)
    f32 dopplerFactor = 1, dopplerMin = 1, dopplerMax = 10;
    u32 dopplerVolumeCurve = 0, dopplerCurve = 0;

    // Type 26, the cone insert (class 0x5F5790, loader 0x5FC770): the cosines of the inner (+0xC) and outer (+0x10) angles
    // around the orientation (+0x1C, in the emitter's axes), and the curves over how far the listener is between them:
    // a volume in dB (+0x14) and a low-pass frequency (+0x18)
    f32 coneInner = 0.866f, coneOuter = 0.504f;
    u32 coneVolumeCurve = 0, coneFilterCurve = 0;
    std::array<f32, 3> coneOrientation{1, 0, 0};
    f32 duration = 0;       // fade in (3) / out (4): seconds
    Volume3d volume3d;      // type 6
    struct Pan {
        std::array<std::array<f32, 8>, 2> positions{}; // +0x10 / +0x30

        // The file stores four values for each side; the exe interleaves them at
        // +0x50..+0x6C. Each row is [axis scale, minimum, maximum, blend spread].
        std::array<std::array<f32, 4>, 2> bounds{};
        std::array<f32, 2> distanceBounds{};            // +0x70/+0x74: blend near/far
        std::array<u32, 8> channelFlags{};             // +0x88
        std::array<f32, 4> spread{};                   // file +0x78/+0x7C/+0x80/+0x84;
                                                      // axis 0 low/high = [0]/[2]
    } pan;

    // User inserts (0x5E6310; the class's defaults are 0x5CB5B0's). flags: byte 0 the source,
    // byte 1 the target, byte 2 how the value is handled (see kUser*).
    f32 rate = 0;           // +0x14: y per second while moving to `goal` (state 2, 0x5CBED0)
    f32 goal = 0;           // +0x18: the value that movement stops at
    u32 insertFlag = 0;     // +0x08 mu_InsertFlag: per-channel mask (low 9 bits)
    u32 lowFrequencyCut = kDefaultLowFrequencyCut;  // type 24, +0x10; 0 in older data becomes 20000
    std::array<u32, 3> filterFrequencies{};  // type 24 v4+: 0x5FE8D0's 3 words
    u32 highCurveKey = 0;         // type 24 v5+, +0x20
    u32 occlusionFrequency = 50;  // type 24, +0x18: floor for the SNF cutoff
    f32 smooth = 1;         // +0x1C mf_SmoothFactor: s += (x - s) * smooth, per update

    // Type 29, the signal insert (class 0xC8DA10, 0x5F6D20): while its instance plays, the signal `signalId`
    // is raised on the tracks of the mask `signalTracks` (0x5F6DA0: start 4 adds, 5 removes)
    u32 signalTracks = 0;   // +0xC
    u32 signalId = 0;       // +0x10

    // The insert types this module reads (the factory 0x5E1250); the loader of each is cited where it is parsed.
    static constexpr u16 kPitch = 1;
    static constexpr u16 kDoppler = 2;
    static constexpr u16 kFadeIn = 3;
    static constexpr u16 kFadeOut = 4;
    static constexpr u16 kPan = 5;
    static constexpr u16 kVolume3d = 6;
    static constexpr u16 kFilter = 24;
    static constexpr u16 kCone = 26;
    static constexpr u16 kMicAngle = 27;
    static constexpr u16 kSignal = 29;

    // The user inserts (RTPC curves, 0x5E6310) are the types 8 to 23.
    static constexpr u16 kFirstUserType = 8;
    static constexpr u16 kEndUserType = 24;

    // The filter's low-frequency cut when the file has none (0 in older data), Hz (type 24, +0x10)
    static constexpr u32 kDefaultLowFrequencyCut = 20000;

    // A user insert's flags: byte 0 is the source, byte 1 the target.
    static constexpr u32 kUserByteMask = 0xFF;
    static constexpr u32 kUserTargetShift = 8;

    // Filter event handler 0x5F5250 registers wall propagation only with this flag.
    static constexpr u32 kFilterPropagation = 0x40000000u;

    // User-insert flag bits (byte 2 and up), from 0x5CC0D0's handlers and 0x5CC650.
    static constexpr u32 kUserLiveOnStart = 0x10000;  // start (event 4) makes it live
    static constexpr u32 kUserStopReset = 0x20000;    // stop (event 2) deactivates it...
    static constexpr u32 kUserStopToMin = 0x40000;    //   ...holding curve(minX)
    static constexpr u32 kUserStopState4 = 0x80000;   //   ...and parks it (state 4)
    static constexpr u32 kUserWrap = 0x100000;        // out of the curve's x range: wrap
    static constexpr u32 kUserHold = 0x200000;        // out of range: hold the end, freeze
    static constexpr u32 kUserMove = 0x400000;        // out of range: move to `goal`
    static constexpr u32 kUserClamp = 0x800000;       // out of range: clamp (the default)
    static constexpr u32 kUserLiveOnStop = 0x1000000; // stop (event 2) makes it live
    bool isUser() const { return type >= kFirstUserType && type < kEndUserType; }  // RTPC curves (0x5E6310)
    u32 userSource() const { return flags & kUserByteMask; }
    u32 userTarget() const { return (flags >> kUserTargetShift) & kUserByteMask; }
};

// The mode flags' top bit (the constructor 0x5D64A0 sets +0x2C to 0x80000000 and the data keeps it for most
// sets): the resource's current slot isn't drawn yet (0x5C9260)
constexpr u32 kModeFlagUninitialised = 0x80000000u;

// Sound sets (.set, tag SET_, versions 8..22; SLib type 3). Loader 0x5E9970 (the type-3
// vtable 0xC8C4A0 + 0x18): u32 version, then {u16 tag; payload} until tag 0. Every tag read
// sets bit `tag` of the override mask (+0x144); a set that names a parent (tag 5) inherits
// every field whose bit isn't set (0x5E9040). Field names are the loader's labels.
// Format notes: docs/formats/sound.md.
struct SoundSet {
    struct AuxSend {
        bool present = false;
        u32 flags = 0;
        Millibel level = kSilence;
        u32 curveKey = 0;
    };

    u32 version = 0;
    u32 overrideMask = 0;    // +0x144: bit n set when tag n was read
    u32 parentKey = 0;       // tag 5
    Millibel volume = 0;     // mi_Volume
    u32 group = 0;           // mu_Group: bus (scene-mix group id)
    u32 fileCount = 0;       // mu_FileCount
    u32 playMode = 0;        // me_PlayMode (8 is read as 0)
    u32 loopBegin = 0;       // mu_FileLoopBegin (chain / sequence modes)
    u32 loopEnd = 0;         // mu_FileLoopEnd
    i32 loopCount = 0;       // mu_FileLoopCount (-1 forever)
    u32 modeFlags = 0;       // mu_ModeFlags: 2 / 4 no-repeat for the random modes
    Millibel volRandomMax = 0;  // mi_VolRandomMax
    Millibel volRandomMin = 0;  // mi_VolRandomMin
    f32 priorityScale = 0;   // mf_PriorityScale
    u16 priority = 0;        // ms_Priority
    u16 playingMax = 0;      // mu_PlayingMaxCount
    u32 playingLimitation = 0;  // me_PlayingLimitation
    u16 flags = 0;           // us_Flags (masked 0x3F9C)
    u32 category = 0;        // mu_CategoryId (Categories.sca)
    u32 xfade = 0;           // m_xfadeDurationOverloading
    u32 microMask = 0;       // mu_MicroMask
    u32 curveKey = 0;        // tag 26 (+0x44)
    std::vector<FileDesc> fileDescs;  // by file slot
    std::vector<u32> files;           // by slot: the referenced key (0x5E9560), usually a .son
    std::vector<u32> fileTypes;       // SLib type of each file reference
    std::vector<Insert> inserts;
    std::array<AuxSend, 4> auxSends;  // tag 20, slots 0..3 (0x5F6EA0; +0xD4)
    u16 auxSendsOwn = 0;      // +0x188: the slots tag 20 gave a send (the parent's not inherited there)
    u16 auxSendsRemoved = 0;  // +0x18A: the slots tag 21 names (none, nor the parent's)

    bool has(u32 tag) const { return (overrideMask >> tag) & 1; }
    const Insert* insert(u16 type) const;

    // The play modes (0x5C7980): 0 sorted, 1 weighted random, 2 chain sorted, 3 chain random,
    // 4 multi (each file by chance), 5 sequence sorted, 6 sequence random, 7 language slot,
    // 9 cross-fading random sequence.
    bool loops() const;  // any file loops
};

SoundSet parseSet(const LyN::Resource::Resource& resource);  // throws core::LoadError

// Fills the fields `child` doesn't override from its (already resolved) parent (0x5E9040).
// Inserts: the parent's inserts of types the child doesn't have are added. Aux sends: a slot the
// child neither sends on nor removes takes the parent's send.
void inheritSet(SoundSet& child, const SoundSet& parent);

// SLib's random draws. Every one of them reads the engine's shared random table and moves its one
// cursor on (DAT_00DB9360, DAT_00DBB360: core::randomTable), the same table and cursor the
// particles, the film grain and MTH_FloatRand read, so a draw here shifts what every later reader
// gets. The exe has seven such readers in SLib (0x5C7980's volume and 0x5CA5E0, 0x5C9510, 0x5D4300,
// 0x5EB6F0, 0x5F2980 and 0x5F6C10), each transcribed here or in system.cpp, in the order the table is
// read; the checks are tools/sound_rng_golden.py (the same functions run by the exe's own code under
// an x86 emulator) and zd_sound --rng-check. 0x5D4300's draw (a random seek on an instance started
// with SLib play flag 8) has no caller: slib::ai's play never sets that flag (0xC33040).
// 0x5CA5E0: a slot in [from, to) drawn with probability weight / sum; -1 (and no draw) when the weights
// add up to 0.1 or less. The sum is the exe's: eight partial sums while at least eight weights are left,
// then groups of four, then the rest, in that order (float addition isn't associative). The last slot
// takes the draw the running sums leave over; the exe's loop reads one weight past the range there,
// which is taken as 0.
i32 weightedDraw(const std::vector<f32>& weights, u32 from, u32 to, Gear::RandomTable& table);

// 0x5EB6F0: the child a random multi-player (.smp mode 1) starts. `cumulative` is its chance table
// as the file stores it, u16 totals (the shipped files: 50, 100, 150): one draw, scaled by the last
// total plus one and rounded half away from zero, and the first child whose total reaches it; 0 (no
// draw) for no child or a last total of 0.
i32 multiPlayerPick(const std::vector<u16>& cumulative, Gear::RandomTable& table);

// 0x5C9510: a file's start delay f_Delay +- f_DeltaDelay, at least 0 (one draw, made for every voice
// 0x5CA2F0 starts, and by 0x5C7EC0 for a file whose f_Delay isn't 0).
f32 startDelayDraw(const FileDesc& file, Gear::RandomTable& table);

// 0x5C7980: the set instance's volume, mi_Volume plus a draw between mi_VolRandomMin and
// mi_VolRandomMax + 1 rounded half away from zero.
i32 volumeDraw(const SoundSet& set, Gear::RandomTable& table);

// 0x5F6C10: the pitch insert's value, a draw between its lower and upper factor that avoids the
// resource's last value (+0x18) by min(span / 2, 0.03): a second draw when the first is too near, then
// the last value moved by the separation. Returns the new value (the exe stores it as +0x18 and
// returns ratio x value).
f32 pitchDraw(const Insert& pitch, f32 last, Gear::RandomTable& table);

}  // namespace LyN::Sound
