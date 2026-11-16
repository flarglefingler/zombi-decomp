#pragma once

#include <memory>

#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "Objects/modifier.h"
#include "Sound/SLib/system.h"
#include "Sound/Snl/Link.h"

// The music (SNL: component class 0x29, the .snl resource, tag "SNL" version 1; constructor
// 0x762390, vtable 0xCA5070, load 0x819450; names from Just Dance 4's symbols, SNL_*.cpp). One
// object has one: _kit_interne's Mng_Music.obj (Mng_Music.snl, naming ZombiU_Musics.sld). The
// gamecode's rabbids::MusicManager starts its entries by name through snl::Interface
// (Sound/Snl/SnlInterface.h); a change from one entry to the next follows the link's transition:
// the current sound fades out, the next starts (and fades in) at their delays, a stinger plays
// over it. Its sounds are ordinary SLib instances (the world's pause holds them, a world's reinit
// ends them). docs/formats/sound.md, Music.
namespace LyN::Sound {

constexpr u32 kComponentMusic = 0x29;

class SnlModifier final : public LyN::Objects::Modifier {
public:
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

    // Tools: the state (+0x38: 0 idle, 1 playing, 2 waiting for a cue, 3 changing, 4 stopped, 5 a
    // change back), the current and next entries (+0x4C, +0x50) and the instances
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
        System::InstanceId sound = 0, mix = 0;
        Millibel volume = 0;
    };

    using Transition = SnlLink::Transition;

    System* system() const;  // the world's SLib (DAT_00D9B7A4); null without sound

    // 0x779160: a sound played with the flags (+0x34; a null sound with `hole`: SLib's hole,
    // looping, flag 1); the modifier is its switch owner and its release callback's (0x7628A0)
    System::InstanceId instancePlay(u32 type, u32 key, bool hole);
    void instanceDestroy(Instance& i);  // SNL::Instance_Destroy 0x777C70
    void instanceStop(Instance& i);     // SNL::Instance_Stop 0x777D10
    void autoDestroy(System::InstanceId id);  // SNL::AutoDestroyInstance 0x777840
    f32 initTriggerClock(const Transition& t);  // SNL::f_InitTriggerClock 0x7786A0
    void nextInstancePlay(u32 idx);   // SNL::NextInstance_Play 0x777D70
    void xtraInstancePlay(u32 idx);   // SNL::XtraInstance_Play 0x778610
    void updateVolume(const Transition& t);  // SNL::UpdateVolume 0x7785D0
    void oldInstanceInit(u32 idx);    // SNL::OldInstance_init 0x7781B0
    void crossBackVolumeInit(const Transition* t);  // SNL::CrossBack_VolumeInit 0x777870
    void oldInstanceFadeOutUpdate();  // SNL::OldInstanceFadeOut_Update 0x777FC0
    void instanceClean();             // SNL::Instance_Clean 0x777B60
    void currInstanceUpdateFadeOutVolume(const Transition& t);  // 0x7779F0
    void nextInstanceUpdateFadeInVolume(const Transition& t);   // 0x777F40
    void allInstanceSetPosition();    // SNL::AllInstance_SetPosition 0x777090

    // SNL::i_GetVolume (0x778C20): a curve's volume (mB) at t / scale (t itself with a scale of 0),
    // its x clamped to the curve's range; 0 without a curve. `done` once past its end (or no curve)
    Millibel volumeGet(f32 t, f32 scale, u32 curveKey, bool* done = nullptr) const;

    // The length a fade lasts: its scale, or its curve's last x (Apply's tests)
    f32 fadeLength(f32 scale, u32 curveKey) const;

    u32 linkKey_ = 0;                        // +0x2C
    std::shared_ptr<const SnlLink> link_;    // +0x30
    u32 playFlags_ = 0x22;                   // +0x34 (the constructor's)
    i32 state_ = 0;                          // +0x38
    f32 clock_ = 0;                          // +0x3C: the time since the transition's point
    i32 currIdx_ = -1, nextIdx_ = -1;        // +0x4C, +0x50
    i32 heldIdx_ = -1;                       // +0x54: the held sound's (transition mode 1)
    i32 oldIdx_ = -1;                        // +0x58
    Instance curr_, next_, xtra_;            // +0x5C, +0x68, +0x74
    Millibel backFrom_ = 0;                  // +0x80: the current's volume when a change back began
    i32 oldRate_ = 0;                        // +0x84: the old's fade-out, mB a second
    i32 backRate_ = 0;                       // +0x88: the current's fade back in, mB a second
    Instance old_, oldXtra_;                 // +0x8C, +0x98
    f32 backTime_ = 0;                       // +0xA4
    f32 oldTime_ = 0;                        // +0xA8
    Instance held_;                          // +0xAC (transition mode 1)
    Gear::Vec3 position_;                    // +0xB8
};

}  // namespace LyN::Sound
