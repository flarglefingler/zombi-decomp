#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "Objects/ObjectModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Abi/SoundInterfaces.h"
#include "Gear/Types.h"
#include "Resource/ResourceContainer.h"

// The game's music, in three parts:
//   SnlLink       the music's description (the .sld resource): its entries, each a sound and an optional scene
//                 mix known by a name, and the transitions from one entry to another.
//   SnlModifier   the music object's SNL modifier (component class 0x29, the .snl resource): plays an entry by
//                 name and changes from one entry to the next through the link's transition, as a small state
//                 machine over SLib instances.
//   SnlInterface  the engine's snl::Interface, the one the gamecode starts and stops the music through.
// Was: SnlModifier.h (SnlModifier), SnlInterface.h (SnlInterface), Link.h (SnlLink; moved first here so that its
// types come before their users).
// Docs: docs/formats/sound.md, Music.

namespace LyN::Sound {

// The music's description (SNL_Link, the .sld resource, tag ".sld" version 6; its load callback
// 0x81A1B0, SNL_Link::p_Callback_Load; names from Just Dance 4's symbols): the music's entries,
// each a sound (a set) and an optional scene mix, known by a name (the music id the gamecode asks
// for), and the transitions from one entry to another. The one shipped is ZombiU_Musics.sld
// (C2D0197B: 103 entries, 42 transitions), which Mng_Music.snl names (Sound/SnlModifier.h).
// docs/formats/sound.md, Music.
class SnlLink {
public:
    struct Entry {
        u32 soundType = 0;   // u_Type: the sound's SLib type (3, a set, in the data; 0 without one)
        u32 sound = 0;       // +0: the sound (loaded as soundType, 0x5C4880)
        u32 mix = 0;         // +4 (version 5 on): a scene mix (SLib type 5) played with it
        u32 name = 0;        // +0xC u_Name (version 0: the index)

        // +8 au_TransitionIdx: the transition (an index into the transitions) to each entry
        std::vector<u32> transitionIdx;
    };

    struct Transition {
        u16 userCount = 0;          // +0 u_UserCount (how many entry pairs use it; not read at run time)
        u16 transitionMode = 0;     // +2 u_TransitionMode (version 6 on): 1 holds the old sound to come back to
        u16 modeStop = 0;           // +4 u_ModeStop: 0 at once, 1 at the next cue of the current wave, 2 at its end
        u16 trigModulo = 0;         // +6 u_TrigModulo: mode 1, only the cues whose index is a multiple
        u32 trigMarkerName = 0;     // +8 u_TrigMarkerName: mode 1, only the cues of that name (0: any)
        u32 fadeOutCurve = 0;       // +0xC the current sound's fade-out (dB over its x)
        f32 fadeOutDelay = 0;       // +0x10 f_FadeOutDelay: when it starts, s after the transition's point
        f32 fadeOutScale = 0;       // +0x14 f_FadeOutScale (version 4 on): its length (0: the curve's x)
        f32 backInDelay = 0;        // +0x18 f_BackInDelay (version 5 on): a change back's fade-in of the current
        f32 backOutDelay = 0;       // +0x1C f_BackOutDelay (version 5 on): a change back's fade-out of the old
        f32 syncPositionDelay = 0;  // +0x20 f_SyncPositionDelay (not read at run time)
        u32 fadeInCurve = 0;        // +0x24 the next sound's fade-in
        f32 fadeInDelay = 0;        // +0x28 f_FadeInDelay: when the next starts, s after the point
        f32 fadeInScale = 0;        // +0x2C f_FadeInScale (version 4 on)
        u32 auxPunchCurve = 0;      // +0x30 the current sound's aux sends' curve
        f32 auxPunchDelay = 0;      // +0x34 f_AuxPunchDelay
        f32 auxPunchScale = 0;      // +0x38 f_AuxPunchScale (version 4 on)
        u32 xtraType = 0;           // u_Type of the stinger
        u32 xtraSound = 0;          // +0x3C a sound played over the change (a stinger)
        f32 xtraSoundDelay = 0;     // +0x40 f_XtraSoundDelay
    };

    // 0x81A1B0, then AfterLoading's BuildEntriesLookup (0x819E00). Throws core::LoadError.
    static SnlLink parse(const LyN::Resource::Resource& resource);

    // SNL_Link::pu_GetEntryIdx (0x81AE90): the entry of that name (the lookup at +0xC, 0xB7E870), -1
    // for none
    i32 entryIdx(u32 name) const;

    // SNL_Link::pt_GetTransition (0x81AE20): the transition from entry `from` to entry `to`: none
    // for the same entry or one past the last; an index past the transitions gives none
    const Transition* transition(u32 from, u32 to) const;

    u32 version = 0;
    std::vector<Entry> entries;          // +4 mu_EntriesCount, +8 mapt_Entries
    std::vector<Transition> transitions; // +0x28 mu_TransitionCount, +0x2C mapt_Transitions

private:
    std::unordered_map<u32, u32> lookup_;  // +0xC: u_Name -> index
};

// The music (SNL: component class 0x29, the .snl resource, tag "SNL" version 1; constructor
// 0x762390, vtable 0xCA5070, load 0x819450; names from Just Dance 4's symbols, SNL_*.cpp). One
// object has one: _kit_interne's Mng_Music.obj (Mng_Music.snl, naming ZombiU_Musics.sld). The
// gamecode's rabbids::MusicManager starts its entries by name through snl::Interface
// (Sound/SnlModifier.h); a change from one entry to the next follows the link's transition:
// the current sound fades out, the next starts (and fades in) at their delays, a stinger plays
// over it. Its sounds are ordinary SLib instances (the world's pause holds them, a world's reinit
// ends them). docs/formats/sound.md, Music.
constexpr u32 kComponentMusic = 0x29;

class SnlModifier final : public LyN::Objects::Modifier {
public:
    // The values of the state machine's state (+0x38)
    static constexpr i32 kStateIdle = 0;           // nothing played yet (or reinitialised)
    static constexpr i32 kStatePlaying = 1;        // an entry plays (the current)
    static constexpr i32 kStateWaitingForCue = 2;  // a change waits for a cue of the current wave
    static constexpr i32 kStateChanging = 3;       // a change runs: the current fades out, the next fades in
    static constexpr i32 kStateStopped = 4;        // stopped (SNL_Stop): the instances fade out
    static constexpr i32 kStateChangeBack = 5;     // a change back to the entry being left, while changing

    SnlModifier(u32 fileKey, u32 objectKey, u32 linkKey, std::shared_ptr<const SnlLink> link);

    // 0x819450: the modifier header, then the .sld's key (+0x2C), whose link the resource manager
    // loads (0x81A1B0 into +0x30). Throws core::LoadError.
    static std::unique_ptr<SnlModifier> load(const LyN::BigFile::Library& library, u32 snlKey, u32 objectKey);

    // SNL::po_Duplicate (0x762DF0): the key and the link (shared), no instance
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;

    // SNL::Destroy (0x762590): every instance destroyed (SLib vt+8)
    ~SnlModifier() override;

    // SNL::Apply (vt+0x38, 0x7771C0), in the object pass
    void apply(f32 dt) override;

    // SNL::Reinit (vt+0x1C, 0x7629D0; the object's init 0x632250, at a world's reinit): every
    // instance destroyed or stopped, the state back to 0
    void reinit() override;

    // SNL::i_StartRq (0x778D20; snl::Interface vt+0xC, SNL_Start): the entry of that name started
    // (from silence) or changed to (through the transition); its instance, 0 when none started
    System::InstanceId startRq(u32 name);

    // SNL::i_StopRq (0x779090; vt+0x10, SNL_Stop): every instance stopped (state 4)
    void stopRq();

    // SNL::i_GetStatus (0x6E58F0; vt+0x14, SNL_StatusGet): 1 while it has a current or next sound
    i32 status() const { return (curr_.sound || next_.sound) ? 1 : 0; }

    // SNL::SetSoundPosition (0x762DC0; vt+0x18, SNL_PosSet): +0xB8, given to every instance
    void soundPositionSet(const Gear::Vec3& position);

    // Tools: the state (+0x38: the kState values above: 0 idle, 1 playing, 2 waiting for a cue, 3 changing,
    // 4 stopped, 5 a change back), the current and next entries (+0x4C, +0x50) and the instances
    i32 state() const { return state_; }
    i32 currentEntry() const { return currIdx_; }
    i32 nextEntry() const { return nextIdx_; }
    f32 clock() const { return clock_; }
    System::InstanceId currentSound() const { return curr_.sound; }
    System::InstanceId nextSound() const { return next_.sound; }
    System::InstanceId xtraSound() const { return xtra_.sound; }
    Millibel currentVolume() const { return curr_.volume; }
    Millibel nextVolume() const { return next_.volume; }
    const SnlLink* link() const { return link_.get(); }

private:
    // SNL::tt_Instance (12 bytes): an entry's sound, its scene mix, the fade volume given to the
    // sound (mB)
    struct Instance {
        System::InstanceId sound = 0;
        System::InstanceId mix = 0;
        Millibel volume = 0;
    };

    using Transition = SnlLink::Transition;

    // The play flags the constructor sets (+0x34), and the one the instances are started with (flag 0x20: the
    // start at the next update)
    static constexpr u32 kDefaultPlayFlags = 0x22;
    static constexpr u32 kPlayFlagStartAtNextUpdate = 0x20;

    System* system() const;  // the world's SLib (DAT_00D9B7A4); null without sound

    // 0x779160: a sound played with the flags (+0x34; a null sound with `hole`: SLib's hole,
    // looping, flag 1); the modifier is its switch owner and its release callback's (0x7628A0)
    System::InstanceId instancePlay(u32 type, u32 key, bool hole);
    void instanceDestroy(Instance& instance);                            // SNL::Instance_Destroy 0x777C70
    void instanceStop(Instance& instance);                               // SNL::Instance_Stop 0x777D10
    void autoDestroy(System::InstanceId id);                             // SNL::AutoDestroyInstance 0x777840
    f32 initTriggerClock(const Transition& transition);                  // SNL::f_InitTriggerClock 0x7786A0
    void nextInstancePlay(u32 entryIndex);                               // SNL::NextInstance_Play 0x777D70
    void xtraInstancePlay(u32 entryIndex);                               // SNL::XtraInstance_Play 0x778610
    void updateVolume(const Transition& transition);                     // SNL::UpdateVolume 0x7785D0
    void oldInstanceInit(u32 entryIndex);                                // SNL::OldInstance_init 0x7781B0
    void crossBackVolumeInit(const Transition* transition);              // SNL::CrossBack_VolumeInit 0x777870
    void oldInstanceFadeOutUpdate();                                     // SNL::OldInstanceFadeOut_Update 0x777FC0
    void instanceClean();                                                // SNL::Instance_Clean 0x777B60
    void currInstanceUpdateFadeOutVolume(const Transition& transition);  // 0x7779F0
    void nextInstanceUpdateFadeInVolume(const Transition& transition);   // 0x777F40
    void allInstanceSetPosition();                                       // SNL::AllInstance_SetPosition 0x777090

    // SNL::i_GetVolume (0x778C20): a curve's volume (mB) at time / scale (the time itself with a scale of 0),
    // its x clamped to the curve's range; 0 without a curve. `done` once past its end (or no curve)
    Millibel volumeGet(f32 time, f32 scale, u32 curveKey, bool* done = nullptr) const;

    // The length a fade lasts: its scale, or its curve's last x (Apply's tests)
    f32 fadeLength(f32 scale, u32 curveKey) const;

    u32 linkKey_ = 0;                        // +0x2C
    std::shared_ptr<const SnlLink> link_;    // +0x30
    u32 playFlags_ = kDefaultPlayFlags;      // +0x34 (the constructor's)
    i32 state_ = kStateIdle;                 // +0x38
    f32 clock_ = 0;                          // +0x3C: the time since the transition's point
    i32 currIdx_ = -1;                       // +0x4C
    i32 nextIdx_ = -1;                       // +0x50
    i32 heldIdx_ = -1;                       // +0x54: the held sound's (transition mode 1)
    i32 oldIdx_ = -1;                        // +0x58
    Instance curr_;                          // +0x5C
    Instance next_;                          // +0x68
    Instance xtra_;                          // +0x74
    Millibel backFrom_ = 0;                  // +0x80: the current's volume when a change back began
    i32 oldRate_ = 0;                        // +0x84: the old's fade-out, mB a second
    i32 backRate_ = 0;                       // +0x88: the current's fade back in, mB a second
    Instance old_;                           // +0x8C
    Instance oldXtra_;                       // +0x98
    f32 backTime_ = 0;                       // +0xA4
    f32 oldTime_ = 0;                        // +0xA8
    Instance held_;                          // +0xAC (transition mode 1)
    Gear::Vec3 position_;                    // +0xB8
};

// The engine's snl::Interface (Abi/SoundInterfaces.h; the exe's snl::Implementation, vtable
// 0xC8FFA4): the music's SNL modifier (Sound/SnlModifier.h) behind the handle. A handle that isn't
// an SNL modifier does nothing (the original would read another modifier's memory).
class SnlInterface final : public snl::Interface {
public:
    bool start(MDF* handle, u32 name) override;                     // 0x6E5920
    void stop(MDF* handle) override;                                // 0x6E5960
    i32 statusGet(MDF* handle) override;                            // 0x6E58F0
    void posSet(MDF* handle, const Gear::Vec3* position) override;  // 0x6E5980
};

}  // namespace LyN::Sound
