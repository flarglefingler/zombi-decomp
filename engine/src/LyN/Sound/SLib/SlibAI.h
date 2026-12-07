#pragma once

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "Abi/SoundInterfaces.h"
#include "Sound/SLib/System/SLibSystem.h"

// The engine's slib::ai (Abi/SoundInterfaces.h; the exe's slib::ai_Implementation, 0xD20FB0) over the sound system
// (Sound/SLib/System/SLibSystem.h).
//   SlibAi  the gamecode's plays of bank items, switch variables, instance parameters, the instances that follow an
//           object, the listeners it sets and the output's mute and volume. The SND_* natives go through it too
//           (Sound/SoundNatives.h), as the exe's go through DAT_00DF81FC.
// Not merged with another file (no "Was:" line).
// Docs: docs/formats/sound.md (the gamecode's interface).

namespace LyN::Sound {

class SlibAi final : public slib::ai {
public:
    // The sound system; null (no sound: the headless mode without --sound, screenshots) plays nothing.
    void setSystem(System* system) {
        system_ = system;
        if (system_) system_->mixer().setMasterGain(outputMuted_ ? 0.0f : outputGain_);
    }

    System* system() const { return system_; }

    // --- slib::ai ---
    void stop(const SLibSound* sound, OBJ* owner) override;                  // 0xC32280
    f32 soundDurationGet(const SLibSound* sound) override;                   // 0xC323A0
    void switchSet(MDF* owner, i32 variable, i32 value) override;            // 0xC32510
    i32 play(const SLibSound* sound, u32 flags, MDF* owner) override;        // 0xC33040
    void instanceStop(i32 instance) override { stop(instance); }             // 0xC32D60
    void instancePause(i32 instance) override;                               // 0xC32950
    void instanceResume(i32 instance) override;                              // 0xC32A10
    void instanceParamSet(i32 instance, u32 id, f32 value) override;         // 0xC32B90

    // 0xC32AF0
    void instanceOwnerSet(i32 instance, OBJ* object, i32 position, i32 orientation, i32 mode) override;

    void instancePosSet(i32 instance, const Gear::Vec3* position) override;  // 0xC32C10
    void objectFalloffSet(OBJ* object, u32 setKey) override;                 // ours (co-op)
    void instanceFalloffSet(i32 instance, u32 setKey) override;              // ours (co-op)
    const SLibSound* bankItemGet(const SnkBank* bank, u32 item) override;    // 0xC33180

    // 0xC33120
    const SnkBank* bankMerge(const SnkBank* target, const SnkBank* source, u32 flags) override;

    // The listeners' objects and positions, kept. [I] What SLib makes of them isn't mirrored: the
    // host's listener is view 0's camera (docs/deviations.md T82)
    bool soundSignalTest(u32 trackMask, i32 id) override {
        return system_ && system_->signalTest(trackMask, u32(id));
    }  // 0xC32380

    void listenerPositionSet(u32 listener, const Gear::Vec3* position) override;          // 0xC333E0
    void listenerObjectSet(u32 listener, OBJ* object) override;                           // 0xC333C0
    void environmentListenerSet(OBJ* object) override { environmentListener_ = object; }  // 0xC337B0
    void emitterRegister(OBJ* object, u32 bone) override;                                 // 0xC33640

    void outputMuteSet(bool mute) override {
        outputMuted_ = mute;
        if (system_) system_->mixer().setMasterGain(outputMuted_ ? 0.0f : outputGain_);
    }

    void outputVolumeSet(f32 linear) override {
        outputGain_ = std::clamp(linear, 0.0f, 1.0f);
        if (system_) system_->mixer().setMasterGain(outputMuted_ ? 0.0f : outputGain_);
    }

    // vt+0x38 (0xC32400): the switch variable a sound plays by (a multi-player's, SLib type 7;
    // 0x5EB9D0), −1 for another sound. MOTION's contact sounds set it to the surface (0x72ED60)
    i32 switchVariableGet(const SLibSound* sound) const;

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
    // The number of listeners (0xC333E0 and 0xC333C0 take a listener below 16)
    static constexpr u32 kListenerCount = 16;

    System* system_ = nullptr;

    // The merged banks (bankMerge), which the kits that took them point at: kept as long as the interface
    std::vector<std::unique_ptr<Bank>> mergedBanks_;
    f32 outputGain_ = 1.0f;
    bool outputMuted_ = false;

    struct Listener {
        OBJ* object = nullptr;
        Gear::Vec3 position{};
        bool positionFixed = false;
    };

    Listener listeners_[kListenerCount];
    OBJ* environmentListener_ = nullptr;

    // The instances following an object, by the object's reference: [I] one destroyed (an
    // explosion's zone, a zombie taken away) leaves its sounds where it last was
    struct Following {
        System::InstanceId instance;
        OBJRef* object;
        u32 bone;  // the bone its position follows (0xFF: the object), 0x5D5700's +0x90
    };

    std::vector<Following> following_;
    std::vector<System::InstanceId> started_;

    // Ours (co-op): the objects whose sounds take another set's falloff (objectFalloffSet), and that set's key
    std::vector<std::pair<const LyN::Objects::GameObject*, u32>> falloffObjects_;
    u32 falloffOf(const LyN::Objects::GameObject* object) const;
};

}  // namespace LyN::Sound
