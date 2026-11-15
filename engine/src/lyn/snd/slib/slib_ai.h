#pragma once

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "abi/slib_ai.h"
#include "snd/slib/system.h"

// The engine's slib::ai (abi/slib_ai.h; the exe's slib::ai_Implementation, 0xD20FB0) over the
// sound system (snd/slib/system.h): the gamecode's plays of bank items, switch variables, instance
// parameters and the instances that follow an object. The SND_* natives go through it too
// (snd/natives.h), as the exe's go through DAT_00DF81FC.
namespace snd {

class SlibAi final : public slib::ai {
public:
    // The sound system; null (no sound: the headless mode without --sound, screenshots) plays nothing.
    void setSystem(System* system) {
        system_ = system;
        if (system_) system_->mixer().setMasterGain(outputMuted_ ? 0.0f : outputGain_);
    }

    System* system() const { return system_; }

    // --- slib::ai ---
    void zd_Stop(const zd_SLIB_Sound* sound, zd_OBJ* owner) override;                     // 0xC32280
    f32 zd_SoundDurationGet(const zd_SLIB_Sound* sound) override;                        // 0xC323A0
    void zd_SwitchSet(zd_MDF* owner, i32 variable, i32 value) override;                  // 0xC32510
    i32 zd_Play(const zd_SLIB_Sound* sound, u32 flags, zd_MDF* owner) override;          // 0xC33040
    void zd_InstanceStop(i32 instance) override { stop(instance); }                      // 0xC32D60
    void zd_InstancePause(i32 instance) override;                                        // 0xC32950
    void zd_InstanceResume(i32 instance) override;                                       // 0xC32A10
    void zd_InstanceParamSet(i32 instance, u32 id, f32 value) override;                  // 0xC32B90

    // 0xC32AF0
    void zd_InstanceOwnerSet(i32 instance, zd_OBJ* object, i32 position, i32 orientation, i32 mode) override;
    void zd_InstancePosSet(i32 instance, const core::Vec3* position) override;           // 0xC32C10
    const zd_SLIB_Sound* zd_BankItemGet(const zd_SNK_Bank* bank, u32 item) override;    // 0xC33180

    // 0xC33120
    const zd_SNK_Bank* zd_BankMerge(const zd_SNK_Bank* target, const zd_SNK_Bank* source, u32 flags) override;

    // The listeners' objects and positions, kept. [I] What SLib makes of them isn't mirrored: the
    // host's listener is view 0's camera (docs/deviations.md T82)
    bool zd_SoundSignalTest(u32 trackMask, i32 id) override {
        return system_ && system_->signalTest(trackMask, u32(id));
    }  // 0xC32380

    void zd_ListenerPositionSet(u32 listener, const core::Vec3* position) override;     // 0xC333E0
    void zd_ListenerObjectSet(u32 listener, zd_OBJ* object) override;                   // 0xC333C0
    void zd_EnvironmentListenerSet(zd_OBJ* object) override { environmentListener_ = object; }  // 0xC337B0
    void zd_EmitterRegister(zd_OBJ* object, u32 bone) override;                          // 0xC33640
    void zd_OutputMuteSet(bool mute) override {
        outputMuted_ = mute;
        if (system_) system_->mixer().setMasterGain(outputMuted_ ? 0.0f : outputGain_);
    }

    void zd_OutputVolumeSet(f32 linear) override {
        outputGain_ = std::clamp(linear, 0.0f, 1.0f);
        if (system_) system_->mixer().setMasterGain(outputMuted_ ? 0.0f : outputGain_);
    }

    // vt+0x38 (0xC32400): the switch variable a sound plays by (a multi-player's, SLib type 7;
    // 0x5EB9D0), −1 for another sound. MOTION's contact sounds set it to the surface (0x72ED60)
    i32 zd_SwitchVariableGet(const zd_SLIB_Sound* sound) const;

    // The slots the natives use: vt+0x74 (0xC32E40, as SND_InstanceIsPlaying maps it: 1 while it
    // plays, else 0) and vt+0x68 (0xC32D60: a stop request, the fade-out inserts run).
    i64 state(i32 instance) const;
    void stop(i32 instance);

    // Once a frame, before the sound system's update: the instances that follow an object take
    // its position (SLib moves them with it; the ended ones are dropped).
    void update();

    // Tools: the instances started since the last call (ZOMBI --headless --sound).
    std::vector<System::InstanceId> takeStarted() { return std::exchange(started_, {}); }

private:
    System* system_ = nullptr;

    // The merged banks (zd_BankMerge), which the kits that took them point at: kept as long as the interface
    std::vector<std::unique_ptr<Bank>> mergedBanks_;
    f32 outputGain_ = 1.0f;
    bool outputMuted_ = false;
    struct zd_Listener {
        zd_OBJ* object = nullptr;
        core::Vec3 position{};
        bool positionFixed = false;
    };

    zd_Listener listeners_[16];
    zd_OBJ* environmentListener_ = nullptr;

    // The instances following an object, by the object's reference: [I] one destroyed (an
    // explosion's zone, a zombie taken away) leaves its sounds where it last was
    struct Following {
        System::InstanceId instance;
        zd_OBJRef* object;
        u32 bone;  // the bone its position follows (0xFF: the object), 0x5D5700's +0x90
    };

    std::vector<Following> following_;
    std::vector<System::InstanceId> started_;
};

}  // namespace snd
