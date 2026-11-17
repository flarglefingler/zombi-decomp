#include "Sound/SLib/Mixer/SLibMixer.h"

#include <algorithm>
#include <cmath>

#include "Sound/SLib/Mixer/Voice.h"

// SLibMixer (source): the native mixer's voice list, the commands of its setters and its render block.
//  - the setters (play, setGain, setMatrix, setPitch, setFilter, the sends, stop, setPaused) build a
//    MixerCommand and submit it: applied at once when the game thread renders (offline), queued for the
//    next block when the platform's audio thread renders;
//  - takeQueued / publish bracket a block on the audio thread: what the game thread queued is taken in the order
//    it was made, and what the game thread reads back (playing, playedFrames, voiceCount) is left;
//  - render() is the block: it zeroes the buses, runs every voice (MixerVoice::render), drops the finished
//    voices, runs the two aux effects over the sends and applies the master gain. It mirrors no single exe
//    routine (SLib's mixer thread feeds XAudio2, whose voices do this), so it stays whole.
// The threads and the queue are described in Sound/SLib/Mixer/SLibMixer.h, where each setter cites the SLib
// routine it stands for (the matrix 0x5D4A70, the pitch 0x5D5390).

namespace LyN::Sound {

namespace {
// De-click ramp when a voice is cut
constexpr f32 kStopSeconds = 0.006f;

// What the audio thread's lists hold before they would have to grow (the first block is the largest allocation)
constexpr size_t kVoiceReserve = 512;
constexpr size_t kRetiredReserve = 256;
constexpr u32 kBlockReserve = 16384;  // output frames of the aux send buffers

// The first voice id (0 means none); the ids go up with every play and wrap past zero back to this
constexpr Mixer::VoiceId kFirstVoiceId = 1;

// The pitch factor a voice accepts: 0x5D5390 clamps the frequency to this range of the source's
constexpr f32 kMinPitch = 0.001f;
constexpr f32 kMaxPitch = 20.0f;

// The cutoff range of a voice's filters in hertz (20 kHz low pass and 0 Hz high pass bypass the filter)
constexpr f32 kMinCutoffHz = 0.0f;
constexpr f32 kMaxCutoffHz = 20000.0f;

// [I] The range the mixer clamps the filters' one-over-Q to (XAudio2's per-source filter takes OneOverQ; the exe's
// own limits are not traced)
constexpr f32 kMinOneOverQ = 0.7f;
constexpr f32 kMaxOneOverQ = 10.0f;
}  // namespace

Mixer::Mixer(u32 outputRate) : outputRate_(outputRate), reverb_(outputRate), echo_(outputRate) {
    newVoices_.reserve(kVoiceReserve);
    published_.reserve(kVoiceReserve);
    taken_.reserve(kVoiceReserve);
    retired_.reserve(kRetiredReserve);
    voices_.reserve(kVoiceReserve);
    incoming_.reserve(kVoiceReserve);
    snapshot_.reserve(kVoiceReserve);
    retiring_.reserve(kRetiredReserve);
    reaped_.reserve(kRetiredReserve);
    reverbSends_.assign(size_t(kBlockReserve) * 2, 0.0f);
    echoSends_.assign(size_t(kBlockReserve) * 2, 0.0f);
}

Mixer::~Mixer() = default;

void Mixer::setRenderOnAudioThread(bool on) {
    if (on == onAudioThread()) return;

    if (on) {
        // What the offline path made is what the game thread reads back until the first block
        snapshot_.clear();
        for (const auto& voice : voices_) {
            snapshot_.push_back({voice->id, voice->playedFrames()});
        }

        std::lock_guard<std::mutex> lock(mutex_);
        published_.swap(snapshot_);
        audioThread_.store(true, std::memory_order_relaxed);

        return;
    }

    // Back to the game thread's own calls: what is queued goes in first, as the next block would take it
    audioThread_.store(false, std::memory_order_relaxed);
    MixerStats::Clock::duration lockWait{};
    takeQueued(lockWait);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        published_.clear();
        taken_.clear();
    }
}

void Mixer::reap() {
    std::lock_guard<std::mutex> reaping(reapMutex_);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (retired_.empty()) return;

        reaped_.swap(retired_);
    }

    reaped_.clear();  // the voices (and their sources) are freed here, outside the lock; the capacity stays
}

MixerVoice* Mixer::find(VoiceId id) const {
    // (the ids go up with every play, and the list keeps the order they were played in)
    const auto found = std::lower_bound(voices_.begin(), voices_.end(), id,
                                        [](const auto& voice, VoiceId wanted) { return voice->id < wanted; });

    return found != voices_.end() && (*found)->id == id ? found->get() : nullptr;
}

Mixer::VoiceId Mixer::play(std::shared_ptr<Source> source, f32 gainLeft, f32 gainRight, f32 delay) {
    if (!source || source->channels() == 0 || source->sampleRate() == 0) return 0;

    stats_.report();
    if (onAudioThread()) reap();

    auto voice = std::make_unique<MixerVoice>(std::move(source), gainLeft, gainRight, delay, outputRate_);
    if (!onAudioThread()) {
        voice->id = nextId_++;
        if (nextId_ == 0) nextId_ = kFirstVoiceId;

        const VoiceId id = voice->id;
        voices_.push_back(std::move(voice));

        return id;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    voice->id = nextId_++;
    if (nextId_ == 0) nextId_ = kFirstVoiceId;

    const VoiceId id = voice->id;
    newVoices_.push_back(std::move(voice));

    return id;
}

void Mixer::submit(const MixerCommand& command, std::span<const f32> matrix) {
    if (!onAudioThread()) {
        apply(command, matrix);
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (command.kind == MixerCommand::Kind::Matrix)
        queued_.addMatrix(command, matrix);
    else
        queued_.add(command);
}

// What each setter does to its voice (operands: Gain a = left, b = right; Pitch a = the factor; Filter a = low
// pass Hz, b = high pass Hz, c = one-over-Q; the sends a = the gain; Pause flag = the new state)
void Mixer::apply(const MixerCommand& command, std::span<const f32> matrix) {
    MixerVoice* voice = find(command.voice);
    if (!voice) return;

    switch (command.kind) {
        case MixerCommand::Kind::Gain:
            if (!voice->stopping) {
                std::fill(voice->target.begin(), voice->target.end(), 0.0f);
                if (voice->channels() == 1) {
                    voice->target[0] = command.a;
                    voice->target[1] = command.b;
                } else {
                    // source channel c goes to output side c % 2
                    for (u32 c = 0; c < voice->channels(); c++)
                        voice->target[size_t(c) * 2 + (c & 1)] = (c & 1) ? command.b : command.a;
                }
            }

            break;
        case MixerCommand::Kind::Matrix:
            if (!voice->stopping && matrix.size() == voice->target.size())
                std::copy(matrix.begin(), matrix.end(), voice->target.begin());

            break;
        case MixerCommand::Kind::Pitch:
            voice->applyPitch(command.a, outputRate_);
            break;
        case MixerCommand::Kind::Filter:
            voice->lowpassHz = command.a;
            voice->highpassHz = command.b;
            voice->oneOverQ = command.c;
            break;
        case MixerCommand::Kind::ReverbSend:
            voice->reverbSend = command.a;
            break;
        case MixerCommand::Kind::EchoSend:
            voice->echoSend = command.a;
            break;
        case MixerCommand::Kind::Stop:
            voice->stopping = true;
            break;
        case MixerCommand::Kind::Pause:
            voice->paused = command.flag;
            break;
    }
}

void Mixer::setGain(VoiceId id, f32 left, f32 right) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::Gain;
    command.voice = id;
    command.a = left;
    command.b = right;
    submit(command);
}

void Mixer::setMatrix(VoiceId id, std::span<const f32> gains) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::Matrix;
    command.voice = id;
    submit(command, gains);
}

void Mixer::setPitch(VoiceId id, f32 pitch) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::Pitch;
    command.voice = id;
    command.a = std::clamp(pitch, kMinPitch, kMaxPitch);
    submit(command);
}

void Mixer::setFilter(VoiceId id, f32 lowHz, f32 highHz, f32 oneOverQ) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::Filter;
    command.voice = id;
    command.a = std::clamp(lowHz, kMinCutoffHz, kMaxCutoffHz);
    command.b = std::clamp(highHz, kMinCutoffHz, kMaxCutoffHz);
    command.c = std::clamp(oneOverQ, kMinOneOverQ, kMaxOneOverQ);
    submit(command);
}

void Mixer::setReverbSend(VoiceId id, f32 gain) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::ReverbSend;
    command.voice = id;
    command.a = std::max(0.0f, gain);
    submit(command);
}

void Mixer::setEchoSend(VoiceId id, f32 gain) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::EchoSend;
    command.voice = id;
    command.a = std::max(0.0f, gain);
    submit(command);
}

void Mixer::setReverb(const ReverbSettings& settings) {
    if (!onAudioThread()) {
        reverb_.set(settings);
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    queuedReverb_ = settings;
}

void Mixer::setEcho(const EchoSettings& settings) {
    if (!onAudioThread()) {
        echo_.set(settings);
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    queuedEcho_ = settings;
}

void Mixer::stop(VoiceId id) {
    if (onAudioThread()) reap();

    MixerCommand command;
    command.kind = MixerCommand::Kind::Stop;
    command.voice = id;
    submit(command);
}

void Mixer::setPaused(VoiceId id, bool paused) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::Pause;
    command.voice = id;
    command.flag = paused;
    submit(command);
}

bool Mixer::playing(VoiceId id) const {
    if (!onAudioThread()) {
        const MixerVoice* voice = find(id);

        return voice && !voice->done;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    for (const VoicePosition& position : published_) {
        if (position.id == id) return true;
    }

    for (VoiceId takenId : taken_) {
        if (takenId == id) return true;
    }

    for (const auto& voice : newVoices_) {
        if (voice->id == id) return true;
    }

    return false;
}

f64 Mixer::playedFrames(VoiceId id) const {
    if (!onAudioThread()) {
        const MixerVoice* voice = find(id);

        return voice ? voice->playedFrames() : 0;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    for (const VoicePosition& position : published_) {
        if (position.id == id) return position.played;
    }

    return 0;
}

size_t Mixer::voiceCount() const {
    if (!onAudioThread()) return voices_.size();

    std::lock_guard<std::mutex> lock(mutex_);

    return published_.size() + taken_.size() + newVoices_.size();
}

// The start of a block: the voices played and the changes made since the last one, in the order they were made
void Mixer::takeQueued(MixerStats::Clock::duration& lockWait) {
    bool reverbChanged = false;
    bool echoChanged = false;
    ReverbSettings reverb;
    EchoSettings echo;

    {
        const auto asked = stats_.enabled() ? MixerStats::Clock::now() : MixerStats::Clock::time_point{};
        std::lock_guard<std::mutex> lock(mutex_);
        if (stats_.enabled()) lockWait += MixerStats::Clock::now() - asked;

        queued_.swap(batch_);
        incoming_.swap(newVoices_);
        for (const auto& voice : incoming_) {
            taken_.push_back(voice->id);
        }

        if (queuedReverb_) {
            reverb = *queuedReverb_;
            queuedReverb_.reset();
            reverbChanged = true;
        }

        if (queuedEcho_) {
            echo = *queuedEcho_;
            queuedEcho_.reset();
            echoChanged = true;
        }
    }

    for (auto& voice : incoming_) {
        voices_.push_back(std::move(voice));
    }

    incoming_.clear();

    if (reverbChanged) reverb_.set(reverb);
    if (echoChanged) echo_.set(echo);

    for (const MixerCommand& command : batch_.commands) {
        const std::span<const f32> matrix =
            command.kind == MixerCommand::Kind::Matrix
                ? std::span<const f32>(batch_.matrices.data() + command.matrixAt, command.matrixCount)
                : std::span<const f32>();

        apply(command, matrix);
    }

    batch_.clear();
}

// The end of a block: what the game thread may read, and the voices to free
void Mixer::publish(MixerStats::Clock::duration& lockWait) {
    snapshot_.clear();
    for (const auto& voice : voices_) {
        snapshot_.push_back({voice->id, voice->playedFrames()});
    }

    const auto asked = stats_.enabled() ? MixerStats::Clock::now() : MixerStats::Clock::time_point{};
    std::lock_guard<std::mutex> lock(mutex_);
    if (stats_.enabled()) lockWait += MixerStats::Clock::now() - asked;

    published_.swap(snapshot_);
    taken_.clear();

    if (!retiring_.empty()) {
        if (retired_.empty()) {
            retired_.swap(retiring_);
        } else {
            for (auto& voice : retiring_) {
                retired_.push_back(std::move(voice));
            }

            retiring_.clear();
        }
    }
}

// One block of the mixer: `frames` interleaved stereo frames into `out` (see the file comment: no exe routine
// mirrors it, so the steps stay in this one function)
void Mixer::render(f32* out, u32 frames) {
    const bool timed = stats_.enabled();
    const auto begun = timed ? MixerStats::Clock::now() : MixerStats::Clock::time_point{};
    MixerStats::Clock::duration lockWait{};
    const bool onAudio = onAudioThread();
    const size_t sampleCount = size_t(frames) * 2;  // two samples (left, right) per frame

    // The buses start silent, and what the game thread queued is applied
    std::fill_n(out, sampleCount, 0.0f);
    if (onAudio) takeQueued(lockWait);

    // (a block longer than the reserve grows the buffers once)
    if (reverbSends_.size() < sampleCount) reverbSends_.resize(sampleCount);
    if (echoSends_.size() < sampleCount) echoSends_.resize(sampleCount);

    std::fill_n(reverbSends_.begin(), sampleCount, 0.0f);
    std::fill_n(echoSends_.begin(), sampleCount, 0.0f);

    // Every voice adds its frames to the output and the sends. The block's last field is the gain a stopping voice
    // loses per output frame; it stays inside the initializer (a named local for it compiles to other instructions).
    MixerBlock block{out,    reverbSends_.data(), echoSends_.data(),
                     frames, outputRate_,         1.0f / (kStopSeconds * outputRate_)};
    for (auto& voice : voices_) {
        voice->render(block);
    }

    // Finished voices are dropped here; the game thread sees them as not playing. On the audio thread they are
    // handed over to be freed there (a free can take the allocator's lock).
    size_t kept = 0;
    for (size_t i = 0; i < voices_.size(); i++) {
        if (voices_[i]->done) {
            if (onAudio)
                retiring_.push_back(std::move(voices_[i]));
            else
                voices_[i].reset();
        } else {
            if (kept != i) voices_[kept] = std::move(voices_[i]);

            kept++;
        }
    }

    voices_.erase(voices_.begin() + std::ptrdiff_t(kept), voices_.end());

    // The aux effects take the sends and add their output; then the mastering voice's scalar
    reverb_.process(out, reverbSends_.data(), frames);
    echo_.process(out, echoSends_.data(), frames);

    const f32 master = masterGain_.load(std::memory_order_relaxed);
    if (master != 1.0f) {
        for (size_t i = 0; i < sampleCount; ++i) {
            out[i] *= master;
        }
    }

    if (onAudio) publish(lockWait);
    if (timed) stats_.record(frames, outputRate_, MixerStats::Clock::now() - begun, lockWait);
}

}  // namespace LyN::Sound
