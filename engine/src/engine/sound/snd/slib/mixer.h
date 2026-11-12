#pragma once

#include <memory>
#include <atomic>
#include <mutex>
#include <span>
#include <vector>

#include "core/types.h"
#include "snd/slib/echo.h"
#include "snd/slib/reverb.h"

// The software voice graph that replaces SLib's XAudio2 voices (0x5C1700 creates the XAudio2
// 2.7 engine with a 48 kHz mastering voice). Voices are PCM sources, resampled to the output
// rate (32 kHz -> 48 kHz for nearly every wave) with a windowed-sinc filter and mixed to
// stereo with one output gain pair per source channel. Levels (set, file, 3D, bus) are
// summed in mB by snd::System; the mixer only sees the final linear matrix.
//
// Threads: the game thread adds voices and sets gains; the platform's audio thread calls
// render(). Both take the mixer's mutex, the game thread only for short updates.
namespace snd {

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
    virtual u32 read(i16* dst, u32 frames) = 0;
    virtual bool ended() const = 0;  // nothing more will ever be read
};

class Mixer {
public:
    using VoiceId = u32;  // 0 = none

    explicit Mixer(u32 outputRate = 48000);
    ~Mixer();

    u32 outputRate() const { return outputRate_; }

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
    // The second aux slot: its echo (snd/slib/echo.h) and a voice's send to it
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

    // Audio thread: mixes `frames` interleaved stereo float frames into `out` (overwrites).
    void render(f32* out, u32 frames);

    struct Kernel;

private:
    struct Voice;
    const Kernel& kernel(f32 cutoff);
    const Kernel& kernelForStep(f64 step);

    u32 outputRate_;
    mutable std::mutex mutex_;
    std::vector<std::unique_ptr<Voice>> voices_;
    std::vector<std::unique_ptr<Kernel>> kernels_;
    Reverb reverb_;
    std::vector<f32> reverbSends_;
    Echo echo_;
    std::vector<f32> echoSends_;
    VoiceId nextId_ = 1;
    std::atomic<f32> masterGain_{1.0f};
};

}  // namespace snd
