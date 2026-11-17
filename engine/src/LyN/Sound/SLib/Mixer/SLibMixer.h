#pragma once

#include <memory>
#include <atomic>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include "Gear/Types.h"
#include "Sound/SLib/Mixer/AuxBus.h"
#include "Sound/SLib/Mixer/Mixer.h"

// SLibMixer (header): the native mixer that stands in for SLib's mixer thread, and the interface of the PCM
// sources it plays.
//  - Source: the PCM of one voice, read on the audio thread (the resident waves, the streams and the chained
//    sources implement it).
//  - Mixer: the voice list, the commands the game thread queues, the two aux effects and the master gain.
// The voices themselves are MixerVoice (Sound/SLib/Mixer/Voice.h); the command queue and the statistics are in
// Sound/SLib/Mixer/Mixer.h and the aux effects in Sound/SLib/Mixer/AuxBus.h. The player of the voices is
// snd::System (Sound/SLib/System/SLibSystem.h). Specified in docs/formats/sound.md (the audio output and the mixer).
//
// The software voice graph that replaces SLib's XAudio2 voices (0x5C1700 creates the XAudio2
// 2.7 engine with a 48 kHz mastering voice). Voices are PCM sources, resampled to the output
// rate (32 kHz -> 48 kHz for nearly every wave) with a windowed-sinc filter and mixed to
// stereo with one output gain pair per source channel. Levels (set, file, 3D, bus) are
// summed in mB by snd::System; the mixer only sees the final linear matrix.
//
// Threads. Offline (the headless runs, the tools, the benchmark) render() is called from the game's own
// thread, between its calls, and the setters change the voices at once. In the window the platform's audio
// thread calls render() (setRenderOnAudioThread): the game thread's calls then only queue what they change
// under a lock held for a few instructions, and render() takes the queue at the start of a block, so a block
// never waits for the game thread, allocates or frees (the mixer's buffers are sized before the first block)
// and mixes exactly as the offline mixer does. What the game thread reads back (playing, playedFrames) is
// what the last block left.
namespace LyN::Sound {

class MixerVoice;

// PCM for one voice, read on the audio thread.
class Source {
public:
    virtual ~Source() = default;
    virtual u32 channels() const = 0;
    virtual u32 sampleRate() const = 0;

    // Data is available (a resident wave has loaded, a stream has prefetched).
    virtual bool ready() const = 0;

    // Copies up to `frames` interleaved PCM16 frames; fewer (or 0) when the data ends or a
    // stream is starved.
    virtual u32 read(i16* destination, u32 frames) = 0;
    virtual bool ended() const = 0;  // nothing more will ever be read
};

// The mixer: owns the voices and renders them into stereo float blocks (see the file comment for its threads).
class Mixer {
public:
    using VoiceId = u32;  // 0 = none

    explicit Mixer(u32 outputRate = 48000);
    ~Mixer();

    u32 outputRate() const { return outputRate_; }

    // The platform's audio thread is about to call (or has stopped calling) render(); call it on the game
    // thread, with the audio output not running.
    void setRenderOnAudioThread(bool on);

    // Starts a voice after `delay` seconds (counted once the source is ready). Source
    // channel c goes to output side c % 2 (mono goes to both).
    VoiceId play(std::shared_ptr<Source> source, f32 gainLeft, f32 gainRight, f32 delay = 0);

    // Gains per output side; changes are ramped over one render block.
    void setGain(VoiceId id, f32 left, f32 right);

    // Row-major [source channel][left, right] matrix, as SLib's 0x5D4A70 builds.
    void setMatrix(VoiceId id, std::span<const f32> gains);

    // Playback rate as a factor of the source's (SLib's per-voice frequency, 0x5D5390:
    // round(sampleRate * clamp(pitch, 0.001, 20)) Hz). Takes effect at the next render block.
    void setPitch(VoiceId id, f32 pitch);

    // XAudio2-style per-source low/high-pass cutoffs. 20 kHz low and 0 Hz high bypass.
    void setFilter(VoiceId id, f32 lowHz, f32 highHz, f32 oneOverQ);
    void setReverbSend(VoiceId id, f32 gain);
    void setReverb(const ReverbSettings& settings);

    // The second aux slot: its echo (Sound/SLib/Mixer/AuxBus.h) and a voice's send to it
    void setEchoSend(VoiceId id, f32 gain);
    void setEcho(const EchoSettings& settings);

    // Mastering voice's linear output scalar. The retail options feed
    // volume/100 to this stage (DLL 0x101A0D00 -> 0x10004820).
    void setMasterGain(f32 gain) { masterGain_.store(gain, std::memory_order_relaxed); }

    // Stops with a short ramp to silence (no click).
    void stop(VoiceId id);

    // A paused voice reads and outputs nothing (its delay waits too) until it's resumed (SLib's
    // instance flag 0x800, the gamecode's SND_InstancePause / Resume: the dialogues' voices)
    void setPaused(VoiceId id, bool paused);

    // False once the voice has played out, was stopped, or never existed.
    bool playing(VoiceId id) const;

    // The source frames a voice has consumed so far: XAudio2's SamplesPlayed for the voice (what SLib's
    // wave instance reports as its position, 0x5D4A20 -> 0x5E80E0), which advances as the audio is pulled; 0 while it
    // waits for its delay or its data, or for an id that isn't playing
    f64 playedFrames(VoiceId id) const;
    size_t voiceCount() const;

    // Audio thread (or the offline renderer): mixes `frames` interleaved stereo float frames into `out`
    // (overwrites).
    void render(f32* out, u32 frames);

private:
    struct VoicePosition {
        VoiceId id;
        f64 played;
    };

    bool onAudioThread() const { return audioThread_.load(std::memory_order_relaxed); }

    // A change to a voice: applied now offline, queued for the next block otherwise
    void submit(const MixerCommand& command, std::span<const f32> matrix = {});
    void apply(const MixerCommand& command, std::span<const f32> matrix);
    MixerVoice* find(VoiceId id) const;

    // Block start and end of render(): what the game thread queued is taken, and what it reads back is left
    void takeQueued(MixerStats::Clock::duration& lockWait);
    void publish(MixerStats::Clock::duration& lockWait);

    // Voices that played out on the audio thread are freed here, on the game thread
    void reap();

    u32 outputRate_;
    std::atomic<bool> audioThread_{false};

    // Shared with the game thread, under mutex_ (a few instructions at a time)
    mutable std::mutex mutex_;
    VoiceId nextId_ = 1;
    std::vector<std::unique_ptr<MixerVoice>> newVoices_;  // played, not yet taken by a block
    MixerCommandBatch queued_;
    std::optional<ReverbSettings> queuedReverb_;
    std::optional<EchoSettings> queuedEcho_;
    std::vector<VoicePosition> published_;               // the voices the last block left, in play order
    std::vector<VoiceId> taken_;                         // taken by the running block, not yet published
    std::vector<std::unique_ptr<MixerVoice>> retired_;   // finished on the audio thread, to be freed

    // The audio thread's (or, offline, the game thread's inside render())
    std::vector<std::unique_ptr<MixerVoice>> voices_;    // in play order, so by id
    MixerCommandBatch batch_;                            // the queue the running block took, applied in order
    std::vector<std::unique_ptr<MixerVoice>> incoming_;  // the new voices the running block took
    std::vector<VoicePosition> snapshot_;                // what the running block will publish
    std::vector<std::unique_ptr<MixerVoice>> retiring_;  // finished in the running block, handed over at its end
    Reverb reverb_;                                      // the first aux slot's effect
    std::vector<f32> reverbSends_;                       // the block's sends to it, interleaved stereo
    Echo echo_;                                          // the second aux slot's effect
    std::vector<f32> echoSends_;                         // the block's sends to it, interleaved stereo
    std::atomic<f32> masterGain_{1.0f};

    std::mutex reapMutex_;                               // one reaper at a time
    std::vector<std::unique_ptr<MixerVoice>> reaped_;    // the retired voices being freed, outside mutex_
    MixerStats stats_;
};

}  // namespace LyN::Sound
